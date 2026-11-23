    // NorthStarCpp weapon data registry. Definitions are authored data,
    // never a second firearm simulation or physical projectile provider.
    class Weapon {
        static #definitions=new Map();
        static #components=new Map();
        static #ammoTypes=new Map();

        static #id(id,label="weapon id") {
            if(typeof id!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_.-]{0,95}$/.test(id))
                throw new TypeError(label+" must be a stable identifier");
            return id;
        }
        static #copy(value,depth=0) {
            if(depth>12)throw new RangeError("Weapon descriptor exceeds nesting limit");
            if(Array.isArray(value))
                return Object.freeze(value.map(v=>Weapon.#copy(v,depth+1)));
            if(value && typeof value==="object") {
                if(Object.getPrototypeOf(value)!==null &&
                   Object.getPrototypeOf(value)!==Object.prototype &&
                   Object.getPrototypeOf(Object.getPrototypeOf(value))!==null)
                    throw new TypeError("Weapon descriptors must contain plain objects");
                const result={};
                for(const [name,item] of Object.entries(value)) {
                    if(["__proto__","prototype","constructor"].includes(name))
                        throw new TypeError("Unsafe weapon descriptor key");
                    if(typeof item==="function" || typeof item==="symbol" ||
                       typeof item==="undefined")
                        throw new TypeError("Weapon descriptors must contain data only");
                    result[name]=Weapon.#copy(item,depth+1);
                }
                return Object.freeze(result);
            }
            if(typeof value==="number" && !Number.isFinite(value))
                throw new RangeError("Weapon descriptor values must be finite");
            if(typeof value==="bigint")
                throw new TypeError("Weapon descriptors cannot contain bigint");
            return value;
        }
        static register(id,profile) {
            Weapon.#id(id);
            if(Weapon.#definitions.has(id))
                throw new Error("Weapon already registered: "+id);
            if(!profile || typeof profile!=="object" || Array.isArray(profile))
                throw new TypeError("Weapon definition must be an object");
            for(const key of ["magazineSize","roundsPerSecond","reloadSeconds",
                               "range","sweepRadius"]) {
                const value=profile[key];
                if(!Number.isFinite(value)||value<=0)
                    throw new RangeError("Weapon definition "+id+" invalid "+key);
            }
            if(!Number.isSafeInteger(profile.magazineSize) ||
               profile.magazineSize>10000)
                throw new RangeError("Weapon magazine size is invalid");
            // Optional authored combat statistics. Legacy profiles without
            // damage/spread data keep their original ballistic behavior.
            for(const key of ["damage","minimumDamage","accuracyDegrees",
                               "aimAccuracyDegrees","damageFalloffStart",
                               "damageFalloffEnd"]) {
                if(profile[key]!==undefined &&
                   (!Number.isFinite(profile[key]) || profile[key]<0))
                    throw new RangeError("Weapon definition "+id+" invalid "+key);
            }
            if(profile.damage!==undefined && profile.damage>1000000)
                throw new RangeError("Weapon damage exceeds safety limit");
            if(profile.minimumDamage!==undefined &&
               (profile.damage===undefined ||
                profile.minimumDamage>profile.damage))
                throw new RangeError("Invalid weapon minimumDamage");
            if(profile.damageFalloffEnd!==undefined &&
               (profile.damageFalloffEnd>profile.range ||
                profile.damageFalloffEnd<=
                    (profile.damageFalloffStart??0)))
                throw new RangeError("Invalid weapon falloff interval");
            if(profile.damageFalloffStart!==undefined &&
               profile.damageFalloffStart>=profile.range)
                throw new RangeError("Invalid weapon damageFalloffStart");
            if((profile.accuracyDegrees??0)>20 ||
               (profile.aimAccuracyDegrees??0)>20 ||
               (profile.aimAccuracyDegrees??0)>
                   (profile.accuracyDegrees??0))
                throw new RangeError("Invalid weapon accuracy cone");
            if(!["semi","auto","burst"].includes(profile.fireMode??"semi"))
                throw new RangeError("Unknown weapon fireMode");
            if((profile.fireMode==="burst") &&
               (!Number.isSafeInteger(profile.burstSize??3) ||
                (profile.burstSize??3)<2 || (profile.burstSize??3)>32))
                throw new RangeError("Burst size must be between 2 and 32");
            if(profile.burstCooldownSeconds!==undefined &&
               (!Number.isFinite(profile.burstCooldownSeconds) ||
                profile.burstCooldownSeconds<0 ||
                profile.burstCooldownSeconds>30))
                throw new RangeError("Invalid weapon burst cooldown");
            if(profile.burstCooldownSeconds!==undefined &&
               (!Number.isFinite(profile.burstCooldownSeconds) ||
                profile.burstCooldownSeconds<0 ||
                profile.burstCooldownSeconds>30))
                throw new RangeError("Invalid weapon burst cooldown");
            if(!["timer","notify"].includes(profile.reloadCommit??"timer"))
                throw new RangeError("Invalid weapon reloadCommit mode");
            if(profile.ammoType!==undefined)
                Weapon.#id(profile.ammoType,"ammo type");
            if(profile.projectileType!==undefined &&
               profile.projectileType!=="hitscan")
                Weapon.#id(profile.projectileType,"projectile type");
            if(typeof profile.prefab!=="string" || !profile.prefab.endsWith(".nprefab"))
                throw new TypeError("Weapon prefab must be a .nprefab asset");
            const descriptor=Weapon.#copy({...profile,id,enabled:true});
            Weapon.#definitions.set(id,descriptor);
            return descriptor;
        }
        static get(id) {
            Weapon.#id(id);
            return Weapon.#definitions.get(id)??null;
        }
        static catalog() {
            return Object.freeze([...Weapon.#definitions.keys()]);
        }
        static unregister(id) {return Weapon.#definitions.delete(Weapon.#id(id));}
        static registerComponent(id,descriptor) {
            Weapon.#id(id,"weapon component id");
            if(Weapon.#components.has(id))
                throw new Error("Weapon component already registered: "+id);
            if(!descriptor || typeof descriptor!=="object" ||
               typeof descriptor.slot!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/.test(descriptor.slot))
                throw new TypeError("Weapon component requires an attachment slot");
            if(descriptor.allowedWeapons!==undefined &&
               (!Array.isArray(descriptor.allowedWeapons) ||
                descriptor.allowedWeapons.some(x=>typeof x!=="string")))
                throw new TypeError("allowedWeapons must be a string array");
            for(const key of ["visualPrefab","worldPrefab"]) {
                if(descriptor[key]!==undefined &&
                   (typeof descriptor[key]!=="string" ||
                    !/^prefabs\/[A-Za-z0-9_./-]+\.nprefab$/.test(descriptor[key]) ||
                    descriptor[key].includes("..")))
                    throw new TypeError("Invalid component "+key);
            }
            if(descriptor.visualPrefab &&
               (typeof descriptor.socket!=="string" ||
                !/^[A-Za-z0-9_]{1,96}$/.test(descriptor.socket)))
                throw new TypeError("Visual attachment requires a socket");
            if(descriptor.fireCue!==undefined &&
               (typeof descriptor.fireCue!=="string" ||
                !/^[A-Za-z][A-Za-z0-9_-]{0,95}$/.test(descriptor.fireCue)))
                throw new TypeError("Invalid suppressor NAC fire cue");
            if(descriptor.fireGainScale!==undefined &&
               (!Number.isFinite(descriptor.fireGainScale) ||
                descriptor.fireGainScale<0 || descriptor.fireGainScale>2))
                throw new RangeError("Invalid suppressor fire gain scale");
            if(descriptor.emitMuzzleFlash!==undefined &&
               typeof descriptor.emitMuzzleFlash!=="boolean")
                throw new TypeError("Invalid suppressor muzzle flash toggle");
            if(descriptor.effect!==undefined) {
                const e=descriptor.effect;
                if(!e || typeof e!=="object" ||
                   !["laser","flashlight","optic","thermal"].includes(e.kind) ||
                   (e.range!==undefined &&
                    (!Number.isFinite(e.range)||e.range<=0||e.range>2000)))
                    throw new TypeError("Invalid weapon accessory effect");
                for(const key of ["originLocal","directionLocal"]) {
                    const v=e[key];
                    if(v!==undefined &&
                       (!v || ![v.x,v.y,v.z].every(Number.isFinite)))
                        throw new TypeError("Invalid accessory "+key);
                }
            }
            const modifiers=descriptor.modifiers??{};
            for(const [key,value] of Object.entries(modifiers)) {
                if(!["magazineSize","roundsPerSecond","reloadSeconds",
                    "range","sweepRadius","aimSweepRadius","damage",
                    "minimumDamage","damageFalloffStart",
                    "damageFalloffEnd","accuracyDegrees",
                    "aimAccuracyDegrees","burstCooldownSeconds"].includes(key) ||
                   !Number.isFinite(value))
                    throw new TypeError("Invalid weapon component modifier: "+key);
            }
            const copy=Weapon.#copy({...descriptor,id});
            Weapon.#components.set(id,copy);
            return copy;
        }
        static component(id) {
            Weapon.#id(id,"weapon component id");
            return Weapon.#components.get(id)??null;
        }
        static unregisterComponent(id) {
            return Weapon.#components.delete(Weapon.#id(id));
        }
        static components() {
            return Object.freeze([...Weapon.#components.keys()]);
        }
        static registerAmmoType(id,{capacity=1000,kind="standard"}={}) {
            Weapon.#id(id,"ammo type");
            if(Weapon.#ammoTypes.has(id))
                throw new Error("Ammo type already registered: "+id);
            if(!Number.isSafeInteger(capacity)||capacity<1 || capacity>1000000 ||
               !["standard","armor_piercing","tracer","explosive","incendiary"].includes(kind))
                throw new RangeError("Invalid ammo type descriptor");
            const descriptor=Object.freeze({id,capacity,kind});
            Weapon.#ammoTypes.set(id,descriptor);
            return descriptor;
        }
        static ammoType(id) {return Weapon.#ammoTypes.get(Weapon.#id(id))??null;}
        static ammoTypes() {return Object.freeze([...Weapon.#ammoTypes.keys()]);}
        static unregisterAmmoType(id) {
            return Weapon.#ammoTypes.delete(Weapon.#id(id));
        }
        static createInventory(options={}) {
            return new WeaponInventory(options);
        }
        static connectReplication(options={}) {
            return new WeaponReplication(options);
        }
    }
