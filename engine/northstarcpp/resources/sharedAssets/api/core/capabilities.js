    class EngineCapabilityError extends Error {
        constructor(capability) {
            super("Native engine capability unavailable: "+capability);
            this.name="EngineCapabilityError";
            this.code="CAPABILITY_UNAVAILABLE";
            this.capability=capability;
        }
    }

    class Capabilities {
        static #routes=Object.freeze({
            "ecs.entities":Object.freeze(["engine.ecs.entities","entities"]),
            "ecs.get":Object.freeze(["engine.ecs.entities","get"]),
            "ecs.getPosition":Object.freeze(["engine.ecs.entities","getPosition"]),
            "ecs.getScript":Object.freeze(["engine.ecs.entities","getScript"]),
            "ecs.has":Object.freeze(["engine.ecs.entities","has"]),
            "ecs.query":Object.freeze(["engine.ecs.entities","query"]),
            "ecs.queryMany":Object.freeze(["engine.ecs.entities","queryMany"]),
            "ecs.setPosition":Object.freeze(["engine.ecs.entities","setPosition"]),
            "physics.contacts":Object.freeze(["engine.physics.contacts","pollContacts"]),
            "physics.raycast":Object.freeze(["engine.physics.queries","raycast"]),
            "physics.sweepSphere":Object.freeze(["engine.physics.queries","sweepSphere"]),
            "physics.sweepSphereChannel":Object.freeze(["engine.physics.queries","sweepSphereChannel"]),
            "audio.voices":Object.freeze(["engine.audio.voices","supportsVoices"]),
            "audio.stopVoice":Object.freeze(["engine.audio.voices","stopVoice"]),
            "audio.pauseVoice":Object.freeze(["engine.audio.voices","pauseVoice"]),
            "particles.emit":Object.freeze(["engine.particles","emit"]),
            "particles.muzzle":Object.freeze(["engine.weaponfx.effects","emitShot"]),
            "particles.impact":Object.freeze(["engine.weaponfx.effects","emitImpact"]),
            "particles.tracer":Object.freeze(["engine.weaponfx.effects","emitTracer"]),
            "assets.open":Object.freeze(["engine.assets.files","open"])
        });
        static #hasMethod(namespace,method) {
            // Real V8 namespace proxies synthesize functions for unknown
            // methods. Ask their owning host; typeof cannot prove support.
            if(typeof engine.call==="function")
                return engine.call("engine.scripting","hasMethod",namespace,method)===true;
            // Plain-object hosts without the native bridge retain structural
            // discovery. The engine itself always uses the host query above.
            let target=engine;
            for(const part of namespace.split(".").slice(1))target=target?.[part];
            return typeof target?.[method]==="function";
        }
        static has(name) {
            if(typeof name!=="string" ||
                !Object.hasOwn(Capabilities.#routes,name))return false;
            const [namespace,method]=Capabilities.#routes[name];
            try {
                if(!Capabilities.#hasMethod(namespace,method))return false;
                // This method reports the selected audio provider's voice
                // ABI support, not merely whether the bridge is registered.
                return name!=="audio.voices" ||
                    engine.audio.voices.supportsVoices()===true;
            }
            catch(_) {return false;}
        }
        static require(name) {
            if(!Capabilities.has(name))
                throw new EngineCapabilityError(name);
            return true;
        }
        static list() {
            return Object.freeze(Object.fromEntries(
                Object.keys(Capabilities.#routes).map(name=>
                    [name,Capabilities.has(name)])));
        }
    }
