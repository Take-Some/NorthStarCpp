    // Single public AI navigation adapter. Native Jolt/NavMesh owns all
    // pathfinding, route caches, pawn motors and movement state.
    class Navigation {
        static #entityId(entity) {
            const id = typeof entity === "string" ? entity : entity?.id;
            if (entity && typeof entity === "object" && entity.alive === false)
                throw new Error("Navigation requires a living Pawn");
            if (typeof id !== "string" || !/^[1-9][0-9]{0,19}$/.test(id))
                throw new TypeError("Navigation requires a stable positive Pawn ID");
            return id;
        }
        static available() {
            return typeof engine.ai?.navigation?.moveTo === "function";
        }
        static moveTo(entity, destination) {
            const id = Navigation.#entityId(entity);
            Contracts.vector(destination, "Navigation destination");
            if (!Navigation.available())
                throw new EngineCapabilityError("ai.navigation.moveTo");
            return Boolean(engine.ai.navigation.moveTo(
                id, destination.x, destination.y, destination.z));
        }
        static stop(entity) {
            const id = Navigation.#entityId(entity);
            const stop = engine.ai?.navigation?.stop;
            if (typeof stop !== "function")
                throw new EngineCapabilityError("ai.navigation.stop");
            return Boolean(stop.call(engine.ai.navigation, id));
        }
        static isMoving(entity) {
            const id = Navigation.#entityId(entity);
            const query = engine.ai?.navigation?.isMoving;
            if (typeof query !== "function")
                throw new EngineCapabilityError("ai.navigation.isMoving");
            return Boolean(query.call(engine.ai.navigation, id));
        }
    }
