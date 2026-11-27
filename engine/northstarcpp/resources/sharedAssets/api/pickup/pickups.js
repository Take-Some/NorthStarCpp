    class PickupSystem extends Script {
        static #cellSize = 16;
        static #visualLimit = 64;
        static #visualStartsPerTick = 8;
        static #nextHintId = 0;
        #types = new Map();
        #placements = new Map();
        #cells = new Map();
        #visible = new Set();
        #clock = 0;
        #collector;
        #inventory;
        #grant;
        #action;
        #spawnRange;
        #hasInteractiveTypes = false;
        #focus = null;
        #hint = null;
        #hintName = null;
        #focusRange = 0;
        #promptKey = "E";
        #hintLayer = "pickup_" + (++PickupSystem.#nextHintId);
        #promptUnavailable = false;
        #focusWarned = false;

        constructor({inventory = new PickupInventory(), grant = null,
                     collector = () => Player.hasPawn ? Scene.get(Player.index) : null,
                     interactKey = NorthStar.modules.engine.Keys.E,
                     promptKey = "E", spawnRange = 24} = {}) {
            super();
            if (!(inventory instanceof PickupInventory) ||
                typeof collector !== "function" ||
                (grant !== null && typeof grant !== "function"))
                throw new TypeError("Invalid pickup inventory, collector or reward handler");
            if (typeof promptKey !== "string" || !promptKey.trim() ||
                promptKey.length > 16)
                throw new TypeError("Invalid pickup prompt key");
            this.#promptKey = promptKey;
            this.#inventory = inventory;
            this.#collector = collector;
            this.#grant = grant;
            this.#spawnRange = Contracts.number(spawnRange, "Pickup streaming radius", 8, 128);
            this.#action = interactKey === null ? null :
                Input.createAction(interactKey, NorthStar.modules.engine.GamepadButtons.Interact);
        }

        get inventory() { return this.#inventory; }
        dispose() { return this.uninstall(); }

        define(type, options) {
            Contracts.identifier(type, "Pickup type");
            if (this.#types.has(type))
                throw new Error("Pickup type already exists: " + type);
            if (this.#types.size >= 256)
                throw new RangeError("Pickup type limit exceeded");

            const {reward, name = type, mode = "touch", radius = 1.4,
                lineOfSight = true, respawnSeconds = 0, prefab = null,
                asset = "", size = .3, mass = 0.5, color = 0x3bb87b,
                rotation = null, hint = "Pick up"} =
                    Contracts.options(options, "Pickup definition");
            if (typeof name !== "string" || !name || name.length > 80 ||
                (mode !== "touch" && mode !== "interact") ||
                typeof lineOfSight !== "boolean" ||
                !Number.isInteger(color) || color < 0 || color > 0xffffff ||
                typeof asset !== "string" || (prefab !== null && asset !== "") ||
                typeof hint !== "string" || hint.length > 60 || !hint.trim())
                throw new TypeError("Invalid pickup definition");
            if (prefab !== null) Contracts.vfs(prefab, ".nprefab", "prefabs/");
            if (asset !== "") {
                const [path, entry, extra] = asset.split("@");
                Contracts.vfs(path, null);
                if (extra !== undefined || (entry !== undefined &&
                    !/^[A-Za-z0-9_. -]{1,80}$/.test(entry)))
                    throw new TypeError("Invalid pickup asset entry");
            }
            Contracts.number(radius, "Pickup collection radius", .1, 8);
            Contracts.number(respawnSeconds, "Pickup respawn time", 0, 86400);
            Contracts.number(size, "Pickup size", .01, 10);
            Contracts.number(mass, "Pickup physical mass", .001, 1000000);
            if(rotation!==null)Contracts.vector(rotation,"Pickup rotation");

            const {kind = "item", id, count = 1} = Contracts.options(reward, "Pickup reward");
            Contracts.identifier(kind, "Reward kind");
            Contracts.identifier(id, "Reward ID");
            if (!Number.isSafeInteger(count) || count < 1 || count > 1000000)
                throw new RangeError("Invalid pickup reward quantity");
            if (kind !== "item" && !this.#grant)
                throw new Error("Pickup reward kind requires a grant handler: " + kind);

            this.#types.set(type, Object.freeze({name, mode, radius, lineOfSight,
                respawnSeconds, prefab, asset, size, mass, color, hint,
                rotation:rotation?Object.freeze({...rotation}):null,
                reward: Object.freeze({kind, id, count})}));
            if (mode === "interact") {
                this.#hasInteractiveTypes = true;
                this.#focusRange = Math.max(this.#focusRange, radius);
            }
            return this;
        }

        place(id, type, position) {
            Contracts.identifier(id, "Pickup placement ID");
            Contracts.vector(position, "Pickup position");
            const definition = this.#types.get(type);
            if (!definition) throw new RangeError("Unknown pickup type: " + type);
            if (this.#placements.has(id)) throw new Error("Duplicate pickup placement: " + id);
            if (this.#placements.size >= 8192) throw new RangeError("Pickup placement limit exceeded");
            const point = Object.freeze({x:position.x, y:position.y, z:position.z});
            const key = PickupSystem.#cellKey(point.x, point.z);
            const entry = {id, type, definition, point, key, visual:null, claiming:false,
                phase:"available", readyAt:0, retryAt:0};
            this.#placements.set(id, entry);
            if (!this.#cells.has(key)) this.#cells.set(key, new Set());
            this.#cells.get(key).add(entry);
            return this.state(id);
        }

        state(id) {
            const entry = this.#placements.get(id);
            if (!entry) return null;
            const phase = this.#phase(entry);
            return Object.freeze({id, type:entry.type, position:entry.point, phase,
                respawnIn:phase === "cooldown" ? entry.readyAt - this.#clock : 0,
                entityId:entry.visual?.id ?? null});
        }

        #phase(entry) {
            return entry.phase === "cooldown" && entry.readyAt <= this.#clock
                ? "available" : entry.phase;
        }

        remove(id) {
            const entry = this.#placements.get(id);
            if (!entry || entry.claiming || !this.#despawn(entry)) return false;
            this.#placements.delete(id);
            this.#removeFromIndex(entry);
            return true;
        }

        #removeFromIndex(entry) {
            const bucket = this.#cells.get(entry.key);
            if (!bucket) return;
            bucket.delete(entry);
            if (!bucket.size) this.#cells.delete(entry.key);
        }

        #syncWorldPosition(entry) {
            const p = entry.visual?.root.position;
            if (!p || ![p.x,p.y,p.z].every(Number.isFinite)) return;
            if (Math.hypot(p.x-entry.point.x,p.y-entry.point.y,
                           p.z-entry.point.z) < 0.025) return;
            const key = PickupSystem.#cellKey(p.x,p.z);
            if (key !== entry.key) {
                this.#removeFromIndex(entry);
                entry.key = key;
                if (!this.#cells.has(key)) this.#cells.set(key,new Set());
                this.#cells.get(key).add(entry);
            }
            entry.point = Object.freeze({x:p.x,y:p.y,z:p.z});
        }

        static #cellKey(x, z) {
            return Math.floor(x / PickupSystem.#cellSize) + ":" +
                Math.floor(z / PickupSystem.#cellSize);
        }

        #near(position) {
            const size = PickupSystem.#cellSize;
            // Keep live bodies just outside the entry radius until the player
            // moves away. New placements still use the authored spawn range.
            const releaseRange = this.#spawnRange * 1.125;
            const candidates = [];
            for (let x = Math.floor((position.x-releaseRange)/size); x <= Math.floor((position.x+releaseRange)/size); ++x)
                for (let z = Math.floor((position.z-releaseRange)/size); z <= Math.floor((position.z+releaseRange)/size); ++z)
                    for (const entry of this.#cells.get(x + ":" + z) ?? []) {
                        if (this.#phase(entry) !== "available") continue;
                        const dx = position.x-entry.point.x, dy = position.y-entry.point.y;
                        const dz = position.z-entry.point.z;
                        const distanceSquared = dx*dx + dy*dy + dz*dz;
                        const range = entry.visual ? releaseRange : this.#spawnRange;
                        if (distanceSquared <= range*range)
                            candidates.push({entry, distance:Math.sqrt(distanceSquared)});
                    }
            candidates.sort((a, b) => a.distance - b.distance ||
                (a.entry.id < b.entry.id ? -1 : a.entry.id > b.entry.id ? 1 : 0));
            return candidates.slice(0, PickupSystem.#visualLimit);
        }

        static #warn(message, error) {
            try { Logger.warn("[engine.pickup] " + message + ": " + String(error)); }
            catch (_) { /* Diagnostics must never abort collection or cleanup. */ }
        }

        #spawn(entry) {
            const {id, point, definition} = entry;
            let object = null;
            try {
                object = definition.prefab
                    ? Factory.prefab(definition.prefab, {
                        position:point, physics:"authored",
                        mass:definition.mass,collision:true})
                    : Scene.spawn({name:definition.name + " [" + id + "]", position:point,
                        mass:definition.mass, size:definition.size, color:definition.color,
                        asset:definition.asset, collision:true});
                const root = object.root ?? object;
                if (!root.alive) throw new Error("Pickup world object was not instantiated");
                const spawnedMass = root.snapshot?.mass;
                if (Number.isFinite(spawnedMass) && spawnedMass <= 0)
                    throw new Error("Pickup prefab must have a positive physical mass: " + id);
                if(definition.rotation) {
                    // Unsupported orientation must never despawn a physical pickup.
                    try {
                        if(typeof root.setRotation!=="function")
                            throw new Error("Body rotation capability is unavailable");
                        root.setRotation(definition.rotation);
                    } catch (error) {
                        PickupSystem.#warn("Body orientation unavailable for " + id,error);
                    }
                }
                entry.visual = {id:root.id, root, object,
                    indices:new Set((object.entities ?? [root]).map(entity=>entity.index))};
                this.#visible.add(entry);
                if (entry.phase === "cooldown") {
                    entry.phase = "available";
                    this.#emit("pickup.respawned", this.state(entry.id));
                }
            } catch (error) {
                try { object?.destroy(); } catch (cleanup) {
                    PickupSystem.#warn("Cleaning up " + id, cleanup);
                }
                entry.retryAt = this.#clock + 2;
                PickupSystem.#warn("Spawning " + id, error);
            }
        }

        #despawn(entry) {
            if (entry.visual) {
                try {
                    entry.visual.object.destroy();
                } catch (error) {
                    if (!entry.visual.cleanupWarned) {
                        entry.visual.cleanupWarned = true;
                        PickupSystem.#warn("Removing " + entry.id, error);
                    }
                    return false;
                }
                entry.visual = null;
                this.#visible.delete(entry);
            }
            return true;
        }

        #emit(name, payload) {
            try { Events.emit(name, payload); }
            catch (error) { PickupSystem.#warn(name, error); }
        }

        #actor() {
            const actor = this.#collector();
            const position = actor?.position;
            if (actor?.alive === false || typeof actor?.id !== "string" ||
                !Number.isSafeInteger(actor.index) || actor.index < 0 ||
                !position || ![position.x,position.y,position.z].every(Number.isFinite))
                return null;
            return {id:actor.id, index:actor.index, position};
        }

        // Aimed world pickups remain physical Jolt bodies. The first physics
        // hit determines focus and blocks interaction through geometry.
        #focusedTarget(actor) {
            if (!actor || !this.#hasInteractiveTypes ||
                typeof Player.eye !== "function") return null;
            let eye, angles;
            try {
                eye = Player.eye();
                angles = Camera.angles();
            } catch (_) { return null; }
            if (!eye || ![eye.x,eye.y,eye.z,angles?.yaw,angles?.pitch]
                .every(Number.isFinite)) return null;
            const {yaw,pitch} = angles, reach = this.#focusRange + 1;
            const direction = {
                x:Math.sin(yaw)*Math.cos(pitch),
                y:Math.sin(pitch),
                z:Math.cos(yaw)*Math.cos(pitch)
            };
            const end = {x:eye.x+direction.x*reach,
                y:eye.y+direction.y*reach,z:eye.z+direction.z*reach};
            let hit;
            try {
                hit = Physics.sweepSphere(eye,end,0.07,actor.index);
            } catch (error) {
                if (!this.#focusWarned) {
                    this.#focusWarned = true;
                    PickupSystem.#warn("Pickup focus physics query",error);
                }
                return null;
            }
            if (!hit || !Number.isSafeInteger(hit.index)) return null;
            for (const entry of this.#visible) {
                if (entry.phase !== "available" ||
                    entry.definition.mode !== "interact" || !entry.visual?.root.alive ||
                    !entry.visual.indices.has(hit.index)) continue;
                const point = entry.visual.root.position ?? entry.point;
                const distance = Math.hypot(actor.position.x-point.x,
                    actor.position.y-point.y,actor.position.z-point.z);
                if (distance <= entry.definition.radius)
                    return {entry,distance};
            }
            return null;
        }

        get focusedId() { return this.#focus?.id ?? null; }

        #setFocus(entry) {
            if (this.#focus === entry) return;
            this.#focus = entry;
            if (!entry) {
                this.#hint?.unmount();
                this.#hintName = null;
                return;
            }
            if (this.#promptUnavailable) return;
            try {
                if (!this.#hint) {
                    this.#hint = UI.createRoot(this.#hintLayer);
                    const viewport = UI.viewportSize() ?? {};
                    const w = Number.isFinite(viewport.width) ? viewport.width : 1920;
                    const h = Number.isFinite(viewport.height) ? viewport.height : 1080;
                    this.#hint.panel("panel", {
                        x:Math.max(0,Math.round(w/2-250)),
                        y:Math.max(0,Math.round(h/2+90)),
                        width:500,height:54,padding:12,
                        background:"#101824dd"
                    }).text("label","",{
                        color:"#f4e4c5ff",height:32,font_scale:2
                    },"panel");
                }
                this.#hintName = this.#promptKey + "  " +
                    entry.definition.hint + ": " + entry.definition.name;
                this.#hint.setText("label",this.#hintName);
                this.#hint.mount();
            } catch (error) {
                this.#promptUnavailable = true;
                PickupSystem.#warn("Pickup UI unavailable",error);
            }
        }

        #tryCollect(entry, actor, distance) {
            const {definition} = entry;
            if (this.#placements.get(entry.id) !== entry || entry.claiming ||
                entry.phase !== "available" || !entry.visual || distance > definition.radius)
                return false;
            entry.claiming = true;
            try {
                if (!entry.visual.root.alive) return false;
                if (definition.lineOfSight && definition.mode === "touch") {
                    const from = {...actor.position, y:actor.position.y + .4};
                    const p = entry.visual.root.position ?? entry.point;
                    const to = {...p, y:p.y + .1};
                    const hit = Math.hypot(from.x-to.x,from.y-to.y,from.z-to.z) > .001
                        ? Physics.raycast(from, to, actor.index) : null;
                    if (hit && !entry.visual.indices.has(hit.index))
                        return false;
                }
                const reward = definition.reward;
                const payload = Object.freeze({id:entry.id, type:entry.type,
                    collectorId:actor.id, reward});
                const granted = reward.kind === "item"
                    ? this.#inventory.add(reward.id, reward.count)
                    : this.#grant(reward, payload);
                if (granted !== true) return false;

                entry.phase = definition.respawnSeconds > 0 ? "cooldown" : "collected";
                entry.readyAt = this.#clock + definition.respawnSeconds;
                if (entry.phase === "collected") this.#removeFromIndex(entry);
                this.#despawn(entry);
                if (this.#focus === entry) this.#setFocus(null);
                this.#emit("pickup.collected", payload);
                return true;
            } catch (error) {
                PickupSystem.#warn("Collecting " + entry.id, error);
                return false;
            } finally {
                entry.claiming = false;
            }
        }

        interact() {
            if (!this.installed || Player.paused) return false;
            const actor = this.#actor();
            const target = this.#focusedTarget(actor);
            this.#setFocus(target?.entry ?? null);
            return !!target && this.#tryCollect(target.entry,actor,target.distance);
        }

        update(dt) {
            const pressed = this.#hasInteractiveTypes &&
                this.#action?.pressed(Input.firstGamepad());
            if (Player.paused) {
                this.#setFocus(null);
                return;
            }
            this.#clock += dt;
            for (const entry of this.#visible) this.#syncWorldPosition(entry);
            const actor = this.#actor();
            const candidates = actor ? this.#near(actor.position) : [];
            const wanted = new Set(candidates.map(({entry}) => entry));
            for (const entry of this.#visible)
                if (!wanted.has(entry) || entry.phase !== "available" ||
                    !entry.visual.root.alive)
                    this.#despawn(entry);

            let remaining = PickupSystem.#visualStartsPerTick;
            for (const {entry, distance} of candidates) {
                if (!this.installed) break;
                if (this.#placements.get(entry.id) !== entry) continue;
                if (!entry.visual && remaining > 0 && entry.retryAt <= this.#clock &&
                    this.#visible.size < PickupSystem.#visualLimit) {
                    --remaining;
                    this.#spawn(entry);
                }
                if (entry.definition.mode === "touch")
                    this.#tryCollect(entry, actor, distance);
            }
            const target = this.#focusedTarget(actor);
            this.#setFocus(target?.entry ?? null);
            if (pressed && target)
                this.#tryCollect(target.entry,actor,target.distance);
        }

        onDestroy() {
            this.#action?.reset();
            this.#setFocus(null);
            this.#hint?.dispose();
            this.#hint = null;
            for (const entry of this.#visible) this.#despawn(entry);
        }
    }
