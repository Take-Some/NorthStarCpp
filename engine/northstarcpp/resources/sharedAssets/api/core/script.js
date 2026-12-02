    // One execution lifetime shared by player, entity, and project scripts.
    // Owned resources are released on stop/uninstall/failure. Callbacks from
    // an old installation never run against a replacement script context.
    class Script {
        #scope=null;
        #context=null;
        #releaseTime=null;
        #options;
        #uninstalling=false;

        constructor(options={}) {
            this.#options=Contracts.options(options,"Script options");
        }
        get installed() { return this.#scope!==null; }
        get context() { return this.#context; }
        get entity() { return this.#context?.entity??null; }
        listen(name,handler) {
            if(!this.#context)throw new Error("Install script before subscribing");
            if(typeof handler!=="function")throw new TypeError("Event handler must be callable");
            const script=this, context=this.#context;
            return context.listen(name,function(...args) {
                return script.#invoke("event "+name,context,()=>handler.apply(this,args));
            });
        }
        own(resource) {
            if(!this.#context)throw new Error("Install script before owning resources");
            return this.#context.own(resource);
        }
        after(seconds,callback) {
            if(!this.#context)throw new Error("Install script before scheduling");
            return this.#context.after(seconds,callback);
        }
        every(seconds,callback) {
            if(!this.#context)throw new Error("Install script before scheduling");
            return this.#context.every(seconds,callback);
        }

        #owns(context) {
            return this.#context===context && !this.#uninstalling;
        }
        #current(context) { return this.#owns(context) && context.active; }
        #report(phase,error) {
            try {
                Logger.warn("[engine.script] "+this.constructor.name+
                    "."+phase+": "+String(error?.stack??error));
            } catch(_) {}
        }
        #uninstallContext(context) {
            if(!this.#owns(context))return;
            try { this.uninstall(); }
            catch(error) { this.#report("cleanup",error); }
        }
        #invoke(phase,context,callback) {
            if(!this.#owns(context))return;
            if(!context.active) { this.#uninstallContext(context); return; }
            try {
                callback();
                if(!context.active)this.#uninstallContext(context);
            }
            catch(error) {
                this.#report(phase,error);
                // A callback may have uninstalled and reinstalled this instance.
                // Its error belongs to the old lifetime, not the new one.
                this.#uninstallContext(context);
            }
        }

        install() {
            if(this.installed)throw new Error("Root script already installed");
            const releaseTime=Time.attach();
            let scope, context;
            try {
                scope=Events.scope();
                context=new ScriptContext(this.#options);
            } catch(error) {
                for(const cleanup of [
                    ()=>scope?.dispose(),()=>context?.dispose(),releaseTime
                ]) {
                    try { cleanup(); }
                    catch(cleanupError) { this.#report("rollback",cleanupError); }
                }
                throw error;
            }
            this.#scope=scope;
            this.#context=context;
            this.#releaseTime=releaseTime;
            try {
                scope.on("start",()=>this.#invoke("start",context,()=>this.start()));
                if(!this.#current(context)) { this.#uninstallContext(context); return this; }
                scope.on("update",dt=>this.#invoke("update",context,()=>{
                    context.tick(dt);
                    if(this.#current(context))this.update(dt);
                }));
                if(!this.#current(context)) { this.#uninstallContext(context); return this; }
                scope.on("stop",()=>{
                    this.#invoke("stop",context,()=>this.stop());
                    this.#invoke("uninstall",context,()=>this.uninstall());
                });
            } catch(error) {
                if(this.#context===context) {
                    try { this.uninstall(); }
                    catch(cleanupError) { this.#report("rollback",cleanupError); }
                }
                throw error;
            }
            return this;
        }

        uninstall() {
            if(!this.#scope || this.#uninstalling)return false;
            this.#uninstalling=true;
            const scope=this.#scope, context=this.#context, releaseTime=this.#releaseTime;
            let failed=false, firstError;
            const cleanup=action=>{
                try { action(); }
                catch(error) {
                    if(!failed) { failed=true; firstError=error; }
                }
            };
            try {
                cleanup(()=>scope.dispose());
                // onDestroy runs while context is still readable and can own
                // final resources that are released in the same teardown.
                try { this.onDestroy(); }
                catch(error) { this.#report("onDestroy",error); }
                cleanup(()=>context?.dispose());
                cleanup(releaseTime);
            } finally {
                this.#scope=null;
                this.#context=null;
                this.#releaseTime=null;
                this.#uninstalling=false;
            }
            // Preserve explicit cleanup failures, after every stage has run.
            if(failed)throw firstError;
            return true;
        }
        start() {}
        update(_dt) {}
        stop() {}
        onDestroy() {}
    }

    class PlayerScript extends Script {
        get enabled() { return Player.enabled; }
        get active() { return Player.enabled && Player.index>=0; }
        get playing() { return this.active && !Player.paused; }
        get options() { return Player.enabled ? Player.config : null; }
    }

    // Entity is a stable, non-owning handle supplied by scene or Factory.
    // Native automatic attachment to Scene ECS components is a separate
    // host capability; no fake getComponent() is installed here.
    class EntityScript extends Script {
        constructor({entity,owner=null}={}) {
            if(!entity || typeof entity.id!=="string" ||
               !Number.isSafeInteger(entity.index) ||
               typeof entity.alive!=="boolean")
                throw new TypeError("EntityScript requires a live Entity handle");
            if(!entity.alive)throw new Error("Cannot attach to a dead Entity");
            super({entity,owner:owner??entity});
        }
        get entity() {
            const entity=super.entity;
            if(!entity)throw new Error("EntityScript is not installed");
            if(!entity.alive)throw new Error("Bound Entity was destroyed");
            return entity;
        }
        start() { this.onStart(); }
        update(dt) {
            if(!this.entity.alive)return;
            this.onUpdate(dt);
        }
        stop() { this.onStop(); }
        onStart() {}
        onUpdate(_dt) {}
        onStop() {}
    }

    class ComponentScript extends EntityScript {
        #component;
        constructor({component, ...options}={}) {
            if(typeof component!=="string" || !component)
                throw new TypeError("ComponentScript needs a component name");
            super(options);
            this.#component=component;
        }
        get componentName() { return this.#component; }
        get component() {
            return ECS.get(this.entity,this.#component);
        }
    }
