    // Single public AI navigation adapter. Native Jolt/NavMesh owns all
    // pathfinding, route caches, pawn motors and movement state.
    class Navigation {
        static #entityId(entity) {
            const id = typeof entity === "string" ? entity : entity?.id;
            if (entity && typeof entity === "object" && entity.alive === false)
                throw new Error("Navigation requires a living Pawn");
            if (typeof id !== "string" || !/^[1-9][0-9]{0,19}$/.test(id))
                throw new TypeError("Navigation requires a stable positive Pawn ID");
            // Keep 64-bit scene IDs as strings: Number would lose precision.
            if (id.length === 20 && id > "18446744073709551615")
                throw new RangeError("Navigation Pawn ID exceeds the unsigned 64-bit range");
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
        // Followers keep their array-order slots while the roster is unchanged.
        // An empty roster disbands the group. moveTo/stop detach a single follower.
        static setGroup(leader, followers, {formation="column", spacing=1.6}={}) {
            const id=Navigation.#entityId(leader);
            if(!Array.isArray(followers) || followers.length>8)
                throw new RangeError("A group supports up to eight followers");
            if(!["column","pairs","wedge"].includes(formation))
                throw new RangeError("Unknown NPC formation");
            Contracts.number(spacing,"Formation spacing",1,8);
            const ids=Array.from(followers, actor=>Navigation.#entityId(actor));
            if(ids.includes(id) || new Set(ids).size!==ids.length)
                throw new RangeError("Group leader and followers must be distinct");
            const service=engine.ai?.navigation;
            if(typeof service?.setGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.setGroup");
            return Boolean(service.setGroup(id,formation,spacing,...ids));
        }
        // Queries return native snapshots; membership and routes stay engine-owned.
        static getGroup(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.getGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.getGroup");
            return service.getGroup(id);
        }
        static removeFromGroup(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.removeFromGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.removeFromGroup");
            return Boolean(service.removeFromGroup(id));
        }
        static disbandGroup(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.disbandGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.disbandGroup");
            return Boolean(service.disbandGroup(id));
        }
        static status(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.status!=="function")
                throw new EngineCapabilityError("ai.navigation.status");
            return service.status(id);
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
