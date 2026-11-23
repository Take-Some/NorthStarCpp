    // Engine-owned hit damage for explicitly registered actors. Do not key
    // damage to recyclable scene indices: always validate their stable IDs.
    class WeaponDamage {
        static #actors=new Map();
        static #maxActors=2048;
        static #point(p) {return p && [p.x,p.y,p.z].every(Number.isFinite);}
        static #valid(id,index) {
            const record=Scene.get(index);
            return record && String(record.id)===id?record:null;
        }
        static register({id,index,health=100,maxHealth=health,
                         armor=0,maxArmor=armor,absorption=.6,
                         team=null,invulnerable=false,
                         onDamage=null,onDeath=null}={}) {
            if(typeof id!=="string" || !/^[0-9]{1,20}$/.test(id) ||
               !Number.isSafeInteger(index) || index<0 ||
               ![health,maxHealth,armor,maxArmor,absorption].every(Number.isFinite) ||
               health<0 || maxHealth<=0 || health>maxHealth ||
               armor<0 || maxArmor<0 || armor>maxArmor ||
               absorption<0 || absorption>1 ||
               (team!==null && (typeof team!=="string" || team.length>64)) ||
               typeof invulnerable!=="boolean" ||
               (onDamage!==null && typeof onDamage!=="function") ||
               (onDeath!==null && typeof onDeath!=="function"))
                throw new TypeError("Invalid WeaponDamage actor descriptor");
            if(!WeaponDamage.#valid(id,index))
                throw new Error("WeaponDamage requires a live stable scene ID");
            if(WeaponDamage.#actors.has(id))
                throw new Error("Damage actor already registered: "+id);
            if(WeaponDamage.#actors.size>=WeaponDamage.#maxActors)
                throw new RangeError("WeaponDamage registry is full");
            const record={id,index,health,maxHealth,armor,maxArmor,
                absorption,team,invulnerable,onDamage,onDeath,
                recent:new Set(),dead:health===0};
            WeaponDamage.#actors.set(id,record);
            return WeaponDamage.state(id);
        }
        static unregister(id) {return WeaponDamage.#actors.delete(id);}
        static clear() {WeaponDamage.#actors.clear();}
        static state(id) {
            const r=WeaponDamage.#actors.get(id);
            if(!r || !WeaponDamage.#valid(id,r.index))return null;
            return Object.freeze({id:r.id,index:r.index,health:r.health,
                maxHealth:r.maxHealth,armor:r.armor,maxArmor:r.maxArmor,
                absorption:r.absorption,team:r.team,dead:r.dead,
                invulnerable:r.invulnerable});
        }
        static targets() {
            const result=[];
            for(const id of WeaponDamage.#actors.keys()) {
                const state=WeaponDamage.state(id);
                if(state)result.push(state);
            }
            return Object.freeze(result);
        }
        static apply({targetIndex,damage,sourceId=null,bypassArmor=0,
                      friendlyFire=false,shotId=null}={}) {
            if(!Number.isSafeInteger(targetIndex) || targetIndex<0 ||
               !Number.isFinite(damage) || damage<0 || damage>1000000 ||
               !Number.isFinite(bypassArmor) || bypassArmor<0 ||
               bypassArmor>1 || typeof friendlyFire!=="boolean" ||
               (sourceId!==null && typeof sourceId!=="string") ||
               (shotId!==null && (typeof shotId!=="string" ||
                                   shotId.length>128)))
                throw new TypeError("Invalid WeaponDamage hit");
            const actor=Scene.get(targetIndex);
            const r=actor?WeaponDamage.#actors.get(String(actor.id)):null;
            if(!r || r.index!==targetIndex ||
               !WeaponDamage.#valid(r.id,targetIndex))return null;
            if(shotId!==null && r.recent.has(shotId))
                return Object.freeze({applied:false,reason:"duplicate",
                    target:WeaponDamage.state(r.id)});
            if(shotId!==null) {
                if(r.recent.size>=128)r.recent.delete(r.recent.values().next().value);
                r.recent.add(shotId);
            }
            const source=sourceId?WeaponDamage.#actors.get(sourceId):null;
            if(r.dead || r.invulnerable ||
               (!friendlyFire && source &&
                (source.id===r.id ||
                 (source.team!==null && source.team===r.team))))
                return Object.freeze({applied:false,reason:r.dead?"dead":
                    r.invulnerable?"invulnerable":"friendly",
                    target:WeaponDamage.state(r.id)});
            const beforeHealth=r.health,beforeArmor=r.armor;
            const protectedDamage=damage*(1-bypassArmor);
            const armorLoss=Math.min(r.armor,protectedDamage*r.absorption);
            const healthLoss=Math.min(r.health,
                Math.max(0,damage-armorLoss));
            r.armor=Math.max(0,r.armor-armorLoss);
            r.health=Math.max(0,r.health-healthLoss);
            const fatal=!r.dead && r.health===0;
            if(fatal)r.dead=true;
            const result=Object.freeze({
                applied:true,damage,healthDamage:healthLoss,
                armorDamage:armorLoss,beforeHealth,beforeArmor,
                killed:fatal,target:WeaponDamage.state(r.id)});
            if(r.onDamage) {
                try{r.onDamage(result);}
                catch(e){Logger.warn("[engine.weapon] Damage callback: "+String(e));}
            }
            if(fatal && r.onDeath) {
                try{r.onDeath(result);}
                catch(e){Logger.warn("[engine.weapon] Death callback: "+String(e));}
            }
            return result;
        }
        static restore({id,health,armor}={}) {
            const r=WeaponDamage.#actors.get(id);
            if(!r || !WeaponDamage.#valid(id,r.index))
                throw new Error("Cannot restore stale damage actor");
            if(![health,armor].every(Number.isFinite) ||
               health<0 || health>r.maxHealth ||
               armor<0 || armor>r.maxArmor)
                throw new RangeError("Invalid damage save values");
            r.health=health;r.armor=armor;r.dead=health===0;
            r.recent.clear();
            return WeaponDamage.state(id);
        }
    }
