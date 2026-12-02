    class ScriptContext {
        #entity;
        #owner;
        #disposers=new Map();
        #disposed=false;
        #scheduler;

        constructor({entity=null,owner=null}={}) {
            this.#entity=entity;
            this.#owner=owner;
            this.#scheduler=new Scheduler();
            Object.freeze(this);
        }
        get entity() { return this.#entity; }
        get owner() { return this.#owner; }
        get active() { return !this.#disposed; }
        get scheduler() { return this.#scheduler; }
        #requireActive() {
            if (this.#disposed) throw new Error("Script context is disposed");
        }
        #cleanup(cleanup) {
            try { cleanup(); }
            catch(error) {
                // A failed diagnostic provider must not interrupt teardown.
                try { Logger.warn("[engine.script] cleanup: "+String(error)); }
                catch(_) {}
            }
        }
        own(resource) {
            this.#requireActive();
            // Owning the same token twice must not destroy it twice.
            if (this.#disposers.has(resource)) return resource;
            const cleanup = typeof resource==="function" ? resource :
                resource && typeof resource.dispose==="function" ?
                    () => resource.dispose() :
                resource && typeof resource.cancel==="function" ?
                    () => resource.cancel() :
                resource && typeof resource.uninstall==="function" ?
                    () => resource.uninstall() :
                resource && typeof resource.destroy==="function" ?
                    () => resource.destroy() : null;
            if (!cleanup) throw new TypeError(
                "Owned resource needs dispose(), cancel(), uninstall() or destroy()");
            this.#disposers.set(resource,cleanup);
            return resource;
        }
        listen(event, callback) {
            this.#requireActive();
            const unsubscribe=Events.on(event,callback);
            // A buffered native event can dispose this context before the
            // subscription token is returned. Release it immediately.
            if (this.#disposed) {
                unsubscribe();
                return unsubscribe;
            }
            return this.own(unsubscribe);
        }
        after(seconds, callback) {
            this.#requireActive();
            return this.#scheduler.after(seconds,callback);
        }
        every(seconds, callback) {
            this.#requireActive();
            return this.#scheduler.every(seconds,callback);
        }
        tick(dt) {
            if (!this.#disposed) this.#scheduler.update(dt);
        }
        dispose() {
            if (this.#disposed) return false;
            this.#disposed=true;
            const disposers=[...this.#disposers.values()].reverse();
            this.#disposers.clear();
            this.#cleanup(()=>this.#scheduler.dispose());
            for(const cleanup of disposers) this.#cleanup(cleanup);
            return true;
        }
    }
