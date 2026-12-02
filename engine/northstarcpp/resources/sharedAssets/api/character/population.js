    // Population service owns only runtime prefab instances it creates.
    // Native C++ retains pose evaluation, collision and skinning authority.
    class CharacterPopulation {
        #seed; #pool; #bag=[]; #last=null; #owned=new Map(); #wardrobe=null;
        static #actions=["relaxed","upstairs","downstairs","upslope","downslope","start","stop","left","right"];
        constructor({seed=1,includeCandidates=false,rig="female_base",randomize=true}={}) {
            if(!Number.isSafeInteger(seed)||seed<0||seed>0xffffffff||typeof includeCandidates!=="boolean"||typeof randomize!=="boolean")
                throw new TypeError("Invalid population options");
            this.#seed=seed>>>0;
            this.#pool=PopulationCatalog.filter(p=>p.rig===rig && (includeCandidates||!p.candidate));
            if(randomize)this.#wardrobe=new CharacterWardrobe({seed,rig,includeCandidates});
            if(!this.#pool.length){
                if(!randomize||!includeCandidates)throw new RangeError("No admitted population presets for "+rig);
                this.#pool=WardrobeCatalog.bases.filter(x=>x.rig===rig&&x.candidate).map(x=>({...x,slots:{}}));
                if(!this.#pool.length)throw new RangeError("No candidate population base for "+rig);
            }
        }
        #random() {
            this.#seed=(Math.imul(1664525,this.#seed)+1013904223)>>>0;
            return this.#seed/4294967296;
        }
        #next() {
            if(!this.#bag.length) {
                this.#bag=this.#pool.slice();
                for(let i=this.#bag.length-1;i>0;--i) {
                    const j=Math.floor(this.#random()*(i+1));
                    [this.#bag[i],this.#bag[j]]=[this.#bag[j],this.#bag[i]];
                }
                const n=this.#bag.length-1;
                if(n>0&&this.#bag[n].id===this.#last)
                    [this.#bag[0],this.#bag[n]]=[this.#bag[n],this.#bag[0]];
            }
            const p=this.#bag.pop();this.#last=p.id;return p;
        }
        get capacity(){return this.#pool.length;}
        nextPreset(){const p=this.#next();return Object.freeze({...p,slots:Object.freeze({...p.slots})});}
        nextLook(){return this.#wardrobe?this.#wardrobe.generate():this.nextPreset();}
        spawn(position,{collision=true}={}) {
            Contracts.vector(position,"Population spawn position");
            if(typeof collision!=="boolean")throw new TypeError("Invalid collision option");
            const look=this.nextLook();
            const p={...look,graph:look.graph??this.#pool[0].graph};
            const inst=Factory.prefab(p.prefab,{position,collision,physics:"authored"});
            try {
                const actor=inst.root;
                if(!actor?.alive||this.#owned.has(actor.id))throw new Error("Invalid population prefab root");
                for(const [slot,model] of Object.entries(p.slots)) {
                    const result=Character.appearance.equip(actor.index,slot,model);
                    if(typeof result!=="string"||!result)throw new Error("Appearance rejected: "+slot);
                }
                if(look.items&&look.items.Hair===null)Character.appearance.unequip(actor.index,"Hair");
                Scene.setAnimationGraph(actor.index,p.graph);
                this.#owned.set(actor.id,{inst,actor,preset:p.id,actions:look.actions??CharacterPopulation.#actions,action:"",speed:0});
                return Object.freeze({actor,preset:p.id,rig:p.rig,look});
            } catch(e) {inst.destroy();throw e;}
        }
        #entry(actor) {
            const e=this.#owned.get(actor?.id);
            if(!e||e.actor!==actor||!actor.alive)throw new Error("Stale or foreign population actor");
            return e;
        }
        setMotion(actor,{speed=0,action=""}={}) {
            Contracts.number(speed,"Population speed",0,4.44);
            if(action!==""&&!CharacterPopulation.#actions.includes(action))
                throw new RangeError("Unknown population action");
            const e=this.#entry(actor);
            if(action&&!e.actions.includes(action))throw new RangeError("Action unavailable for this rig");
            if(speed!==e.speed) {
                Scene.setAnimationGraphParameter(actor.index,"speed",speed);e.speed=speed;
            }
            if(e.action!==action) {
                if(e.action)Scene.setAnimationGraphParameter(actor.index,e.action,0);
                if(action)Scene.setAnimationGraphParameter(actor.index,action,1);
                e.action=action;
            }
        }
        despawn(actor) {
            const e=this.#owned.get(actor?.id);
            if(!e||e.actor!==actor)return false;
            e.inst.destroy();this.#owned.delete(actor.id);return true;
        }
        clear() {for(const e of [...this.#owned.values()])this.despawn(e.actor);}
        get size(){return this.#owned.size;}
    }
