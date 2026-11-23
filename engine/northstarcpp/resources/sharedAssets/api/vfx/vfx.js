    // Engine.VFX: one replaceable, typed facade for independent visual domains.
    // The native provider owns particle and decal state. These methods never
    // perform physics queries, deal damage or silently create scene entities.
    class VFXExplosions {
        static emit({position,radius=1,intensity=1}={}) {
            Contracts.vector(position,"Explosion position");
            Contracts.number(radius,"Explosion radius",.1,30);
            Contracts.number(intensity,"Explosion intensity",.05,5);
            if(typeof engine.vfx?.explosions?.emit!=="function")
                throw new EngineCapabilityError("vfx.explosions");
            return Boolean(engine.vfx.explosions.emit(
                position.x,position.y,position.z,radius,intensity));
        }
    }
    class VFXFire {
        static start({position,radius=.25,lifetime=30}={}) {
            Contracts.vector(position,"Fire position");
            Contracts.number(radius,"Fire radius",.05,12);
            Contracts.number(lifetime,"Fire lifetime",.05,3600);
            if(typeof engine.vfx?.fire?.start!=="function")
                throw new EngineCapabilityError("vfx.fire");
            const handle=engine.vfx.fire.start(
                position.x,position.y,position.z,radius,lifetime);
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new Error("Native VFX fire did not return a valid handle");
            return handle;
        }
        static stop(handle) {
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new RangeError("Fire handle must be a positive integer");
            if(typeof engine.vfx?.fire?.stop!=="function")
                throw new EngineCapabilityError("vfx.fire");
            return Boolean(engine.vfx.fire.stop(handle));
        }
    }
    class VFXWeather {
        static configure({type="clear",intensity=0}={}) {
            if(!["clear","rain","snow"].includes(type))
                throw new RangeError("Unknown VFX weather precipitation");
            Contracts.number(intensity,"Precipitation intensity",0,1);
            if(typeof engine.vfx?.weather?.configure!=="function")
                throw new EngineCapabilityError("vfx.weather");
            return Boolean(engine.vfx.weather.configure(type,intensity));
        }
        static state() {
            if(typeof engine.vfx?.weather?.state!=="function")
                return Object.freeze({type:"clear",intensity:0});
            const state=engine.vfx.weather.state();
            if(!state || typeof state!=="object" ||
               !["clear","rain","snow"].includes(state.type) ||
               !Number.isFinite(state.intensity))
                throw new TypeError("Malformed native VFX weather state");
            return Object.freeze({...state});
        }
    }
    class VFXDecals {
        static add({position,normal,width=.09,height=.09,
                    lifetime=180,materialId=0}={}) {
            Contracts.vector(position,"Decal contact position");
            Contracts.vector(normal,"Decal surface normal");
            Contracts.number(width,"Decal width",.01,3);
            Contracts.number(height,"Decal height",.01,3);
            Contracts.number(lifetime,"Decal lifetime",.05,86400);
            if(!Number.isSafeInteger(materialId)||materialId<0||materialId>8)
                throw new RangeError("Physical surface category must be 0..8");
            if(typeof engine.vfx?.decals?.add!=="function")
                throw new EngineCapabilityError("vfx.decals");
            const handle=engine.vfx.decals.add(
                position.x,position.y,position.z,
                normal.x,normal.y,normal.z,
                width,height,lifetime,materialId);
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new Error("Native VFX decal did not return a valid handle");
            return handle;
        }
        static remove(handle) {
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new RangeError("Decal handle must be a positive integer");
            if(typeof engine.vfx?.decals?.remove!=="function")
                throw new EngineCapabilityError("vfx.decals");
            return Boolean(engine.vfx.decals.remove(handle));
        }
    }
    class VFXParticles {
        static stats() {
            if(typeof engine.vfx?.particles?.stats!=="function")
                return Object.freeze({backend:"unavailable",particles:0,decals:0});
            const stats=engine.vfx.particles.stats();
            if(!stats || !Number.isSafeInteger(stats.particles) ||
               !Number.isSafeInteger(stats.decals) ||
               typeof stats.backend!=="string")
                throw new TypeError("Malformed native particle telemetry");
            return Object.freeze({...stats});
        }
    }
    class VFX {
        static get explosions(){return VFXExplosions;}
        static get fire(){return VFXFire;}
        static get weather(){return VFXWeather;}
        static get decals(){return VFXDecals;}
        static get particles(){return VFXParticles;}
    }
