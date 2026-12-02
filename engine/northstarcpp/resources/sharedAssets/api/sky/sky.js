    // Render Sky facade. The world owns sky state; the renderer consumes its snapshot.
    // State and simulation live in the native engine.render.sky provider; all GPU
    // backends consume one snapshot. Never create a duplicate JS clock.
    class Sky {
        static #native(method) {
            const fn=engine.render.sky?.[method];
            if(typeof fn!=="function")
                throw new EngineCapabilityError("engine.render.sky."+method);
            return fn;
        }
        static configure(settings={}) {
            if(!settings || typeof settings!=="object" || Array.isArray(settings))
                throw new TypeError("Sky.configure requires a settings object");
            const booleans=new Set(["enabled","paused","sun","moon","stars","clouds"]);
            const ranges={
                timeOfDay:[0,24],
                dayLengthSeconds:[30,86400],
                latitudeDegrees:[-90,90],
                dayOfYear:[1,365],
                moonPhase:[0,1],
                cloudCoverage:[0,1],
                cloudSpeed:[0,1],
                windHeadingDegrees:[-360,360],
                windGustiness:[0,1],
                haze:[0,1],
                fogDensity:[0,.25],
                sunIntensity:[0,8],
                moonIntensity:[0,4],
                starDensity:[0,1]
            };
            for(const [name,value] of Object.entries(settings)) {
                if(booleans.has(name)) {
                    if(typeof value!=="boolean")
                        throw new TypeError("Sky."+name+" must be boolean");
                    continue;
                }
                if(name==="mode") {
                    if(!["procedural","drawable","hybrid","disabled"].includes(value))
                        throw new RangeError("Invalid Sky mode");
                    continue;
                }
                if(name==="drawable" || name==="preset") {
                    if(typeof value!=="string" || value.length>512)
                        throw new TypeError("Sky."+name+" must be a string");
                    continue;
                }
                const range=ranges[name];
                if(!range)throw new RangeError("Unknown Sky property: "+name);
                if(typeof value!=="number" || !Number.isFinite(value) ||
                   value<range[0] || value>range[1] ||
                   (name==="timeOfDay" && value===24) ||
                   (name==="dayOfYear" && !Number.isInteger(value)))
                    throw new RangeError("Sky."+name+" out of range");
            }
            Sky.#native("configure")(JSON.stringify(settings));
            return Sky.state();
        }
        static state() {
            const source=Sky.#native("state")();
            if(!source || typeof source!=="object" ||
               !source.sunDirection || !source.moonDirection)
                throw new Error("engine.render.sky returned invalid state");
            return Object.freeze({
                ...source,
                sunDirection:Object.freeze({...source.sunDirection}),
                moonDirection:Object.freeze({...source.moonDirection})
            });
        }
        static enable(enabled=true) {
            if(typeof enabled!=="boolean")
                throw new TypeError("Sky.enable expects boolean");
            return Sky.configure({enabled});
        }
        static pause(paused=true) {
            if(typeof paused!=="boolean")
                throw new TypeError("Sky.pause expects boolean");
            return Sky.configure({paused});
        }
        static configureWindSources(sources) {
            if(!Array.isArray(sources) || sources.length>512)
                throw new RangeError("Wind sources must be an array of at most 512 entries");
            const kinds=new Set(["gust_front","radial_blast","vortex","downwash","thermal"]);
            const ranges={
                x:[-1e7,1e7],y:[-1e7,1e7],z:[-1e7,1e7],
                radiusM:[.01,100000],speedMps:[0,200],
                directionX:[-1e3,1e3],directionZ:[-1e3,1e3],
                delaySeconds:[0,86400],durationSeconds:[0,86400]
            };
            for(const source of sources) {
                if(!source || typeof source!=="object" || Array.isArray(source) ||
                   !kinds.has(source.kind))
                    throw new TypeError("Wind source needs a valid kind");
                for(const name of ["x","y","z","radiusM","speedMps"])
                    if(!Object.hasOwn(source,name))
                        throw new RangeError("Wind source missing "+name);
                for(const [key,value] of Object.entries(source)) {
                    if(key==="kind")continue;
                    const range=ranges[key];
                    if(!range || typeof value!=="number" || !Number.isFinite(value) ||
                       value<range[0] || value>range[1])
                        throw new RangeError("Invalid wind source field "+key);
                }
            }
            Sky.#native("configureWindSources")(JSON.stringify(sources));
            return Sky.state();
        }
        static clearWindSources() {
            Sky.#native("clearWindSources")();
            return Sky.state();
        }
        static configureAtmosphere(features) {
            if(!Array.isArray(features)||features.length>256)
                throw new RangeError("Sky atmosphere requires at most 256 features");
            Sky.#native("configureAtmosphere")(JSON.stringify(features));
            return Sky.state();
        }
        static clearAtmosphere() {return Sky.configureAtmosphere([]);}
        static atmosphereAt(position) {
            if(!position||![position.x,position.y,position.z].every(Number.isFinite))
                throw new RangeError("Atmosphere sample requires world XYZ metres");
            return Object.freeze(Sky.#native("atmosphereAt")(position.x,position.y,position.z));
        }
        static windAt(position) {
            if(!position || typeof position!=="object" || Array.isArray(position))
                throw new TypeError("Sky.windAt needs a world position");
            const {x,y,z}=position;
            if(![x,y,z].every(Number.isFinite))
                throw new RangeError("Sky wind position is not finite");
            return Object.freeze(Sky.#native("windAt")(x,y,z));
        }
        static setObserver(position) {
            if(!position || ![position.x,position.y,position.z].every(Number.isFinite))
                throw new RangeError("Sky listener position requires world XYZ metres");
            Sky.#native("setObserver")(position.x,position.y,position.z);
            return true;
        }
        static registerLightningStrike(position) {
            if(!position || ![position.x,position.y,position.z].every(Number.isFinite))
                throw new RangeError("Lightning strike requires world XYZ metres");
            Sky.#native("registerLightningStrike")(position.x,position.y,position.z);
            return Sky.state().lightningStrike;
        }
        static requestAmbient(position) {
            if(!position || typeof position!=="object" || Array.isArray(position))
                throw new TypeError("Sky.requestAmbient needs a world position");
            for(const axis of ["x","y","z"])
                if(typeof position[axis]!=="number" ||
                   !Number.isFinite(position[axis]))
                    throw new RangeError("Sky ambient position is not finite");
            return Sky.#native("requestAmbient")(
                position.x,position.y,position.z);
        }
        static pollAmbient(ticket) {
            if(!Number.isSafeInteger(ticket) || ticket<1)
                throw new RangeError("Sky ambient ticket must be positive integer");
            return Sky.#native("pollAmbient")(ticket);
        }
        static setTimeOfDay(hours,minutes=0) {
            if(!Number.isInteger(hours)||hours<0||hours>23 ||
               !Number.isInteger(minutes)||minutes<0||minutes>59)
                throw new RangeError("Sky time must be 00:00..23:59");
            // Explicitly opting into celestial time also enables the sky.
            return Sky.configure({enabled:true,timeOfDay:hours+minutes/60});
        }
        static setDayLength(seconds) {
            return Sky.configure({enabled:true,dayLengthSeconds:seconds});
        }
        static importWeatherProfiles(vfsPath) {
            if(typeof vfsPath!=="string" || vfsPath.length===0 ||
               vfsPath.length>200 || vfsPath.startsWith("/") ||
               vfsPath.includes(":") || vfsPath.includes("\\") ||
               vfsPath.includes(".."))
                throw new RangeError("Weather catalog must be a project VFS path");
            return Number(Sky.#native("importWeatherProfiles")(vfsPath));
        }
        static setWeatherPreset(preset,fadeSeconds=0) {
            if(!["clear","scattered","overcast","rain","storm","hurricane","snow","fog"].includes(preset) && !/^rpf9\/[a-z0-9_]{1,60}$/.test(preset))
                throw new RangeError("Unknown NorthStar sky weather preset");
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Weather fade must be 0..3600 seconds");
            Sky.#native("setWeatherPreset")(preset,fadeSeconds);
            return Sky.state();
        }
        static clearWeatherPreset(fadeSeconds=0) {
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Weather fade must be 0..3600 seconds");
            Sky.#native("clearWeatherPreset")(fadeSeconds);
            return Sky.state();
        }
        // Timecycle profiles are authored data. No extra JS clock exists;
        // the native simulation samples this curve at the world's time.
        static #timeCycleValues(values) {
            if(!values || typeof values!=="object" || Array.isArray(values))
                throw new TypeError("Timecycle values must be an object");
            const limits={
                sunIntensity:8, moonIntensity:4, cloudCoverage:1,
                fogDensity:.25, haze:1, starDensity:1
            };
            if(Object.keys(values).length!==6)
                throw new RangeError("Timecycle requires all six atmosphere fields");
            for(const [name,value] of Object.entries(values)) {
                if(!Object.hasOwn(limits,name) || typeof value!=="number" ||
                   !Number.isFinite(value) || value<0 || value>limits[name])
                    throw new RangeError("Invalid timecycle field: "+name);
            }
            return values;
        }
        static configureTimeCycle(keys) {
            if(!Array.isArray(keys) || keys.length<1 || keys.length>64)
                throw new RangeError("Timecycle requires 1..64 keys");
            for(const key of keys) {
                if(!key || typeof key!=="object" || Array.isArray(key) ||
                   Object.keys(key).length!==7 ||
                   typeof key.hour!=="number" || !Number.isFinite(key.hour) ||
                   key.hour<0 || key.hour>=24)
                    throw new RangeError("Invalid timecycle hour or key");
                const {hour,...values}=key;
                Sky.#timeCycleValues(values);
            }
            Sky.#native("configureTimeCycle")(JSON.stringify(keys));
            return Sky.state();
        }
        static clearTimeCycle() {
            Sky.#native("clearTimeCycle")();
            return Sky.state();
        }
        static setTimeCycleModifier(values,fadeSeconds=0) {
            Sky.#timeCycleValues(values);
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Timecycle fade must be 0..3600 seconds");
            Sky.#native("setTimeCycleModifier")(JSON.stringify(values),fadeSeconds);
            return Sky.state();
        }
        static clearTimeCycleModifier(fadeSeconds=0) {
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Timecycle fade must be 0..3600 seconds");
            Sky.#native("clearTimeCycleModifier")(fadeSeconds);
            return Sky.state();
        }
        // Native parsing owns the versioned schema. This facade bounds UTF-8
        // bytes without relying on browser-only TextEncoder availability.
        static configureCloudProfile(xml) {
            if(typeof xml!=="string")
                throw new TypeError("Sky.configureCloudProfile expects an XML string");
            if(xml.length===0 || xml.length>65536 || xml.trim().length===0)
                throw new RangeError("Cloud profile XML must contain 1..65536 UTF-8 bytes");
            let bytes=0;
            for(const character of xml) {
                const code=character.codePointAt(0);
                bytes+=code<=0x7f?1:code<=0x7ff?2:code<=0xffff?3:4;
                if(bytes>65536)
                    throw new RangeError("Cloud profile XML exceeds 65536 UTF-8 bytes");
            }
            Sky.#native("configureCloudProfile")(xml);
            return Sky.state();
        }
        static exportCloudProfile() {
            const xml=Sky.#native("exportCloudProfile")();
            if(xml!==null && typeof xml!=="string")
                throw new Error("engine.render.sky returned an invalid cloud profile");
            return xml;
        }
        static clearCloudProfile() {
            Sky.#native("clearCloudProfile")();
            return Sky.state();
        }
        static setCloudCoverage(coverage) {
            return Sky.configure({enabled:true,clouds:true,cloudCoverage:coverage});
        }
        static setClouds(settings={}) {
            if(typeof settings==="number")
                settings={coverage:settings};
            if(!settings || typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setClouds expects coverage or object");
            const accepted=new Set(["enabled","coverage","speed"]);
            for(const key of Object.keys(settings))
                if(!accepted.has(key))
                    throw new RangeError("Unknown Sky cloud property: "+key);
            const next={enabled:true};
            if(settings.enabled!==undefined)next.clouds=settings.enabled;
            else next.clouds=true;
            if(settings.coverage!==undefined)
                next.cloudCoverage=settings.coverage;
            if(settings.speed!==undefined)
                next.cloudSpeed=settings.speed;
            return Sky.configure(next);
        }
        static setSun(settings={}) {
            if(typeof settings==="boolean")settings={enabled:settings};
            if(!settings || typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setSun expects boolean or object");
            for(const key of Object.keys(settings))
                if(key!=="enabled"&&key!=="intensity")
                    throw new RangeError("Unknown Sky sun property: "+key);
            const next={enabled:true,sun:settings.enabled??true};
            if(settings.intensity!==undefined)next.sunIntensity=settings.intensity;
            return Sky.configure(next);
        }
        static setMoon(settings={}) {
            if(typeof settings==="boolean")settings={enabled:settings};
            if(!settings||typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setMoon expects boolean or object");
            for(const key of Object.keys(settings))
                if(!["enabled","intensity","phase"].includes(key))
                    throw new RangeError("Unknown Sky moon property: "+key);
            const next={enabled:true,moon:settings.enabled??true};
            if(settings.intensity!==undefined)next.moonIntensity=settings.intensity;
            if(settings.phase!==undefined)next.moonPhase=settings.phase;
            return Sky.configure(next);
        }
        static setStars(settings={}) {
            if(typeof settings==="boolean")settings={enabled:settings};
            if(!settings||typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setStars expects boolean or object");
            for(const key of Object.keys(settings))
                if(key!=="enabled"&&key!=="density")
                    throw new RangeError("Unknown Sky stars property: "+key);
            const next={enabled:true,stars:settings.enabled??true};
            if(settings.density!==undefined)next.starDensity=settings.density;
            return Sky.configure(next);
        }
        // Explicit deterministic stepping is intended for scripted events or
        // tests; ordinary frame time is advanced by the engine.
        static advance(seconds) {
            if(typeof seconds!=="number" || !Number.isFinite(seconds) ||
               seconds<0||seconds>1)
                throw new RangeError("Sky.advance must be 0..1 seconds");
            Sky.#native("advance")(seconds);
            return Sky.state();
        }
        static reset() {
            Sky.#native("reset")();
            return Sky.state();
        }
        static get timeOfDay(){return Sky.state().timeOfDay;}
        static get sunDirection(){return Sky.state().sunDirection;}
        static get moonDirection(){return Sky.state().moonDirection;}
        static get daylight(){return Sky.state().daylight;}
    }
