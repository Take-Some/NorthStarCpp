    // GPU-optional weapon accessory bridge. Never fake a camera-space laser
    // or claim native lighting if the selected renderer has no provider.
    class WeaponAccessories {
        static #provider=null;
        static #active=new Map();
        static #point(p) {return !!p && [p.x,p.y,p.z].every(Number.isFinite);}
        static supports(kind) {
            if(!["laser","flashlight","optic","thermal"].includes(kind))
                throw new RangeError("Invalid accessory kind");
            return typeof WeaponAccessories.#provider?.[kind]==="function";
        }
        static provide(adapter) {
            if(WeaponAccessories.#provider)
                throw new Error("Accessory provider already installed");
            if(!adapter || typeof adapter.clear!=="function")
                throw new TypeError("Accessory provider requires clear(key)");
            for(const kind of ["laser","flashlight","optic","thermal"])
                if(adapter[kind]!==undefined && typeof adapter[kind]!=="function")
                    throw new TypeError("Invalid accessory provider method: "+kind);
            WeaponAccessories.#provider=adapter;
            return Object.freeze({dispose() {
                if(WeaponAccessories.#provider!==adapter)return false;
                for(const key of WeaponAccessories.#active.keys())
                    try{adapter.clear(key);}catch(e) {
                        Logger.warn("[engine.weapon] Accessory cleanup: "+String(e));
                    }
                WeaponAccessories.#active.clear();
                WeaponAccessories.#provider=null;
                return true;
            }});
        }
        static traceLaser({weaponIndex,originLocal={x:0,y:0,z:0},
                           directionLocal={x:0,y:0,z:1},
                           range=100,ignoreIndex=-1}={}) {
            if(!Number.isSafeInteger(weaponIndex)||weaponIndex<0 ||
               !WeaponAccessories.#point(originLocal) ||
               !WeaponAccessories.#point(directionLocal) ||
               !Number.isSafeInteger(ignoreIndex)||ignoreIndex< -1 ||
               !Number.isFinite(range)||range<=0||range>2000)
                throw new TypeError("Invalid laser trace");
            const length=Math.hypot(directionLocal.x,directionLocal.y,
                directionLocal.z);
            if(length<1e-6)throw new RangeError("Zero laser direction");
            const from=Scene.attachmentPoint(weaponIndex,originLocal);
            const ahead=Scene.attachmentPoint(weaponIndex,{
                x:originLocal.x+directionLocal.x/length*.1,
                y:originLocal.y+directionLocal.y/length*.1,
                z:originLocal.z+directionLocal.z/length*.1});
            if(!WeaponAccessories.#point(from) ||
               !WeaponAccessories.#point(ahead))return null;
            const lengthWorld=Math.hypot(ahead.x-from.x,
                ahead.y-from.y,ahead.z-from.z);
            if(lengthWorld<1e-6)return null;
            const forward={x:(ahead.x-from.x)/lengthWorld,
                y:(ahead.y-from.y)/lengthWorld,
                z:(ahead.z-from.z)/lengthWorld};
            const end={x:from.x+forward.x*range,
                y:from.y+forward.y*range,z:from.z+forward.z*range};
            const hit=Collision.raycast(from,end,ignoreIndex);
            const fraction=hit && Number.isFinite(hit.fraction)?
                Math.max(0,Math.min(1,hit.fraction)):1;
            const position={x:from.x+(end.x-from.x)*fraction,
                y:from.y+(end.y-from.y)*fraction,
                z:from.z+(end.z-from.z)*fraction};
            return Object.freeze({origin:Object.freeze({...from}),
                direction:Object.freeze(forward),
                position:Object.freeze(position),
                hitIndex:hit?.index??-1,
                normal:WeaponAccessories.#point(hit?.normal)?
                    Object.freeze({...hit.normal}):null,
                distance:fraction*range,hasHit:hit!=null});
        }
        static update({ownerId,weaponIndex,components=[],ignoreIndex=-1}={}) {
            if(typeof ownerId!=="string"||!ownerId ||
               !Number.isSafeInteger(weaponIndex)||weaponIndex<0 ||
               !Array.isArray(components)||components.length>32)
                throw new TypeError("Invalid accessory request");
            const provider=WeaponAccessories.#provider;
            if(!provider)return Object.freeze({supported:false,updated:0});
            const seen=new Set();let updated=0;
            for(const entry of components) {
                if(!entry.active)continue;
                const effect=Weapon.component(entry.id)?.effect;
                const kind=effect?.kind;
                if(!["laser","flashlight","optic","thermal"].includes(kind) ||
                   typeof provider[kind]!=="function")continue;
                const key=ownerId+":"+weaponIndex+":"+entry.slot;
                let pose=null;
                try {
                    if(kind==="laser") {
                        pose=WeaponAccessories.traceLaser({
                            weaponIndex,
                            originLocal:effect.originLocal,
                            directionLocal:effect.directionLocal,
                            range:effect.range??100,ignoreIndex});
                    }else if(kind==="flashlight") {
                        const origin=effect.originLocal??{x:0,y:0,z:0};
                        const from=Scene.attachmentPoint(weaponIndex,origin);
                        const to=Scene.attachmentPoint(weaponIndex,{
                            x:origin.x,y:origin.y,z:origin.z+.1});
                        if(WeaponAccessories.#point(from) &&
                           WeaponAccessories.#point(to)) {
                            const n=Math.hypot(to.x-from.x,to.y-from.y,to.z-from.z);
                            if(n>.00001)pose={origin:from,direction:{
                                x:(to.x-from.x)/n,y:(to.y-from.y)/n,
                                z:(to.z-from.z)/n}};
                        }
                    }else pose={};
                    if(pose===null)continue;
                    provider[kind]({key,ownerId,weaponIndex,
                        slot:entry.slot,config:effect,pose});
                    seen.add(key);
                    WeaponAccessories.#active.set(key,ownerId);
                    ++updated;
                } catch(e) {
                    Logger.warn("[engine.weapon] Accessory provider "+kind+
                        ": "+String(e));
                }
            }
            for(const [key,owner] of WeaponAccessories.#active)
                if(owner===ownerId && !seen.has(key)) {
                    try{provider.clear(key);}
                    catch(e){Logger.warn("[engine.weapon] Clear accessory: "+String(e));}
                    WeaponAccessories.#active.delete(key);
                }
            return Object.freeze({supported:true,updated});
        }
        static release(ownerId) {
            const provider=WeaponAccessories.#provider;
            for(const [key,owner] of WeaponAccessories.#active) {
                if(owner!==ownerId)continue;
                if(provider)try{provider.clear(key);}
                catch(e){Logger.warn("[engine.weapon] Clear accessory: "+String(e));}
                WeaponAccessories.#active.delete(key);
            }
        }
    }
