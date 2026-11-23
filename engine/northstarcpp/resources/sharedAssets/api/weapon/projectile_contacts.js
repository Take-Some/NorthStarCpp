    // Real Jolt contact-driven explosive projectile lifecycle. One native
    // dispatcher, bounded active records, stable-ID anti-reuse and cleanup.
    class WeaponProjectileContacts {
        static #active=new Map();
        static #unsubscribe=null;
        static #stop=null;
        static #expire(record) {
            WeaponProjectileContacts.#active.delete(record.index);
            // Never delete a new actor that reuses the expired entity index.
            if(String(Scene.get(record.index)?.id)!==record.id)return;
            try {
                if(record.provider.despawn(record.index)===false)
                    Logger.warn("[engine.weapon] Projectile despawn rejected");
            } catch(e) {
                Logger.warn("[engine.weapon] Projectile despawn: "+String(e));
            }
        }
        static #contacts(events,dt) {
            for(const [index,record] of WeaponProjectileContacts.#active) {
                record.age+=Number.isFinite(dt)&&dt>0?dt:0;
                const scene=Scene.get(index);
                if(!scene || String(scene.id)!==record.id ||
                   record.age>=record.archetype.lifetime)
                    WeaponProjectileContacts.#expire(record);
            }
            for(const event of events) {
                if(event.phase!==0 || event.response!==2)continue;
                for(const index of new Set([event.first,event.second])) {
                    const record=WeaponProjectileContacts.#active.get(index);
                    if(!record)continue;
                    const actor=Scene.get(index);
                    WeaponProjectileContacts.#active.delete(index);
                    if(actor && String(actor.id)===record.id &&
                       actor.position &&
                       [actor.position.x,actor.position.y,actor.position.z]
                           .every(Number.isFinite)) {
                        try {
                            WeaponExplosions.detonate({
                                position:actor.position,
                                radius:record.archetype.blastRadius,
                                damage:record.archetype.damage,
                                minimumDamage:record.archetype.minimumDamage,
                                impulse:record.archetype.blastImpulse,
                                sourceId:record.sourceId,
                                shotId:"projectile:"+record.id
                            });
                        }catch(e) {
                            Logger.warn("[engine.weapon] Projectile blast: "+String(e));
                        }
                    }
                    WeaponProjectileContacts.#expire(record);
                }
            }
            if(WeaponProjectileContacts.#active.size===0)
                WeaponProjectileContacts.#disconnect();
        }
        static #disconnect() {
            const fn=WeaponProjectileContacts.#unsubscribe;
            const stop=WeaponProjectileContacts.#stop;
            WeaponProjectileContacts.#unsubscribe=null;
            WeaponProjectileContacts.#stop=null;
            if(fn)fn();
            if(stop)stop();
        }
        static track({index,archetype,provider,ownerIndex}={}) {
            if(!Number.isSafeInteger(index)||index<0 ||
               !archetype || archetype.kind!=="explosive" ||
               !Number.isFinite(archetype.blastRadius) ||
               archetype.blastRadius<=0 ||
               typeof provider?.despawn!=="function")
                throw new Error("Explosive projectiles require native despawn and blast contract");
            const actor=Scene.get(index);
            if(!actor || typeof actor.id!=="string" ||
               WeaponProjectileContacts.#active.has(index))
                throw new Error("Explosive projectile must have a unique scene identity");
            if(WeaponProjectileContacts.#active.size>=256)
                throw new RangeError("Explosive projectile budget reached");
            if(!WeaponProjectileContacts.#unsubscribe) {
                WeaponProjectileContacts.#unsubscribe=Physics.onContacts(
                    (events,dt)=>WeaponProjectileContacts.#contacts(events,dt));
                if(typeof Events!=="undefined")
                    WeaponProjectileContacts.#stop=Events.on("stop",()=>
                        WeaponProjectileContacts.clear());
            }
            const source=ownerIndex>=0?Scene.get(ownerIndex):null;
            WeaponProjectileContacts.#active.set(index,{
                index,id:actor.id,archetype,sourceId:source?.id??null,
                provider,age:0});
            return true;
        }
        static clear(provider=null) {
            for(const record of [...WeaponProjectileContacts.#active.values()])
                if(provider===null || record.provider===provider)
                    WeaponProjectileContacts.#expire(record);
            if(WeaponProjectileContacts.#active.size===0)
                WeaponProjectileContacts.#disconnect();
        }
        static get activeCount() {return WeaponProjectileContacts.#active.size;}
    }
