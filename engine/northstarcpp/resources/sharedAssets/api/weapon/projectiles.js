    // Native-physics projectile adapter. No simulated JS projectile fallback.
    class WeaponProjectiles {
        static #types=new Map();
        static #provider=null;
        static register(id,{kind="ballistic",speed=100,gravity=9.81,
                            lifetime=10,radius=.025,damage=0,
                            blastRadius=0,blastImpulse=0,minimumDamage=0}={}) {
            if(typeof id!=="string" ||
               !/^[A-Za-z][A-Za-z0-9_.-]{0,95}$/.test(id) ||
               WeaponProjectiles.#types.has(id))
                throw new TypeError("Invalid projectile id");
            if(!["ballistic","explosive","thrown"].includes(kind) ||
               ![speed,gravity,lifetime,radius,damage].every(Number.isFinite) ||
               speed<=0 || gravity<0 || lifetime<=0 || radius<=0 || damage<0 ||
                ![blastRadius,blastImpulse,minimumDamage].every(Number.isFinite) ||
                blastRadius<0 || blastRadius>100 || blastImpulse<0 ||
                blastImpulse>100000 || minimumDamage<0 || minimumDamage>damage ||
                (blastRadius>0 && kind!=="explosive"))
                throw new RangeError("Invalid projectile data");
            const data=Object.freeze({id,kind,speed,gravity,lifetime,radius,
                damage,blastRadius,blastImpulse,minimumDamage});
            WeaponProjectiles.#types.set(id,data);
            return data;
        }
        static get(id) {return WeaponProjectiles.#types.get(id)??null;}
        static list() {return Object.freeze([...WeaponProjectiles.#types.keys()]);}
        static unregister(id) {return WeaponProjectiles.#types.delete(id);}
        static provide(adapter) {
            if(WeaponProjectiles.#provider)
                throw new Error("Projectile provider already installed");
            if(!adapter || typeof adapter.spawn!=="function")
                throw new TypeError("Native projectile provider needs spawn");
            WeaponProjectiles.#provider=adapter;
            return Object.freeze({dispose() {
                if(WeaponProjectiles.#provider!==adapter)return false;
                WeaponProjectileContacts.clear(adapter);
                WeaponProjectiles.#provider=null;
                return true;
            }});
        }
        static available(id) {
            const type=WeaponProjectiles.get(id);
            const provider=WeaponProjectiles.#provider;
            return Boolean(type && provider &&
                (typeof provider.supports!=="function" ||
                 provider.supports(type.kind,type.id)));
        }
        static launch({type,weaponIndex,muzzleLocal,
                       barrelAxisLocal={x:0,y:0,z:1},
                       ejectionLocal=null,ownerIndex=-1,
                       aimDirection=null}={}) {
            if(!WeaponProjectiles.available(type))
                throw new Error("Native projectile provider unavailable: "+type);
            const point=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            const unit=v=>{
                if(!point(v))throw new TypeError("Invalid projectile direction");
                const n=Math.hypot(v.x,v.y,v.z);
                if(n<1e-6)throw new RangeError("Zero projectile direction");
                return {x:v.x/n,y:v.y/n,z:v.z/n};
            };
            if(!Number.isSafeInteger(weaponIndex)||weaponIndex<0 ||
               !Number.isSafeInteger(ownerIndex)||ownerIndex< -1 ||
               !point(muzzleLocal))
                throw new TypeError("Invalid projectile weapon socket");
            const axis=unit(barrelAxisLocal);
            const muzzle=Scene.attachmentPoint(weaponIndex,muzzleLocal);
            const ahead=Scene.attachmentPoint(weaponIndex,{
                x:muzzleLocal.x+axis.x*.1,
                y:muzzleLocal.y+axis.y*.1,
                z:muzzleLocal.z+axis.z*.1
            });
            if(!point(muzzle)||!point(ahead))
                throw new Error("Native muzzle frame unavailable");
            const barrel=unit({x:ahead.x-muzzle.x,
                y:ahead.y-muzzle.y,z:ahead.z-muzzle.z});
            const direction=aimDirection?unit(aimDirection):barrel;
            const eject=ejectionLocal?
                Scene.attachmentPoint(weaponIndex,ejectionLocal):null;
            if(ejectionLocal && !point(eject))
                throw new Error("Native casing socket unavailable");
            const x=eject?Scene.attachmentPoint(weaponIndex,{
                x:ejectionLocal.x+.1,y:ejectionLocal.y,z:ejectionLocal.z}):null;
            const y=eject?Scene.attachmentPoint(weaponIndex,{
                x:ejectionLocal.x,y:ejectionLocal.y+.1,z:ejectionLocal.z}):null;
            if(eject&&(!point(x)||!point(y)))
                throw new Error("Native ejection basis unavailable");
            const casing=eject?{origin:eject,
                right:unit({x:x.x-eject.x,y:x.y-eject.y,z:x.z-eject.z}),
                up:unit({x:y.x-eject.x,y:y.y-eject.y,z:y.z-eject.z})}:null;
            const request=Object.freeze({
                archetype:WeaponProjectiles.get(type),weaponIndex,ownerIndex,
                origin:Object.freeze({...muzzle}),direction:Object.freeze({...direction})
            });
            if(request.archetype.blastRadius>0 &&
               (typeof Physics?.onContacts!=="function" ||
                typeof WeaponProjectiles.#provider.despawn!=="function"))
                throw new Error("Native explosive projectile needs collision and despawn provider");
            const projectile=WeaponProjectiles.#provider.spawn(request);
            const index=projectile?.entityIndex;
            // A provider must prove that it created an actual physical
            // scene actor, not merely return an arbitrary success flag.
            const actor=Number.isSafeInteger(index) && index>=0?
                Scene.get(index):null;
            if(!actor || !Number.isFinite(actor.mass) || actor.mass<=0)
                throw new Error("Projectile provider did not create a physics actor");
            if(request.archetype.blastRadius>0) {
                try {
                    WeaponProjectileContacts.track({index,provider:WeaponProjectiles.#provider,
                        archetype:request.archetype,ownerIndex});
                }catch(error) {
                    try{WeaponProjectiles.#provider.despawn(index);}
                    catch(cleanup) {
                        Logger.warn("[engine.weapon] Failed projectile cleanup: "+
                            String(cleanup));
                    }
                    throw error;
                }
            }
            return Object.freeze({muzzle,barrelDirection:barrel,
                direction,hit:null,blocked:false,casing,projectile});
        }
    }
