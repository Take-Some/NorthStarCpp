    class Particles {
        static available(effect = "weapon.muzzle") {
            if(effect==="weapon.muzzle")
                return typeof engine.weaponfx?.effects?.emitShot==="function";
            if(effect==="weapon.impact")
                return typeof engine.weaponfx?.effects?.emitImpact==="function";
            if(effect==="weapon.tracer")
                return typeof engine.weaponfx?.effects?.emitTracer==="function";
            return typeof engine.particles?.emit==="function";
        }
        static emit(effect, {position,direction={x:0,y:1,z:0},normal=null,end=null,surface="unknown",scale=1} = {}) {
            if (typeof effect !== "string" ||
                !/^[a-zA-Z0-9_.:-]{1,96}$/.test(effect))
                throw new TypeError("Particle effect identifier is invalid");
            Contracts.vector(position,"Particle position");
            Contracts.vector(direction,"Particle direction");
            Contracts.number(scale,"Particle scale",Number.MIN_VALUE,100);
            const len = Math.hypot(direction.x,direction.y,direction.z);
            if (len < 1e-6) throw new RangeError("Particle direction must be nonzero");
            const dir = {x:direction.x/len,y:direction.y/len,z:direction.z/len};
            if(effect==="weapon.impact") {
                Contracts.vector(normal,"Collision surface normal");
                if(typeof surface!=="string" ||
                   !["unknown","metal","concrete","wood","soil","glass",
                     "organic"].includes(surface))
                    throw new RangeError("Invalid collision surface identifier");
                if(scale!==1)throw new RangeError(
                    "Native impact intensity is determined by the emitter");
                if(!Particles.available(effect))return false;
                return Boolean(engine.weaponfx.effects.emitImpact(
                    position.x,position.y,position.z,
                    normal.x,normal.y,normal.z,dir.x,dir.y,dir.z,
                    surface));
            }
            if(effect==="weapon.tracer") {
                Contracts.vector(end,"Ballistic endpoint");
                if(scale!==1)throw new RangeError("Tracer scale is fixed");
                if(!Particles.available(effect))return false;
                return Boolean(engine.weaponfx.effects.emitTracer(
                    position.x,position.y,position.z,end.x,end.y,end.z));
            }
            if (effect === "weapon.muzzle") {
                if (scale !== 1)
                    throw new RangeError("Native muzzle effect has no scale support");
                if (!Particles.available(effect))
                    throw new Error("Native muzzle effect provider unavailable");
                return Boolean(engine.weaponfx.effects.emitShot(position.x,position.y,position.z,
                    dir.x,dir.y,dir.z));
            }
            if (!Particles.available(effect))
                throw new Error("Generic particle provider unavailable: "+effect);
            // Optional provider ABI: emit({effect,position,direction,scale}).
            return Boolean(engine.particles.emit({effect,position,direction:dir,scale}));
        }
        static tryEmit(effect, options = {}) {
            if (!Particles.available(effect)) return false;
            return Particles.emit(effect, options);
        }
    }
