// NorthStarCpp shared Character.js: project-agnostic OOP character controller.
// The project provides asset VFS paths and animation names; the renderer
// evaluates the requested skeleton and cannot assume any particular avatar.
(() => {
    "use strict";

    if (typeof NorthStar !== "object" || !NorthStar.character ||
        typeof NorthStar.character.registerController !== "function")
        throw new Error("Character.js requires the NorthStarSDK bootstrap");

    const {Endorphin} = NorthStar.modules.engine;

    class CharacterController {
        #resources;
        #states;
        #animationNames;
        #tuning;
        #hideInFirstPerson;
        #firstPersonArms;
        #selectAnimation;
        #initialHeading;
        #visualHeading=0;
        #turn=null;
        #turnClips=[];
        #entityIndex = -1;
        #motion;
        #motionState;
        #locomotion;
        #eventMotion = null;
        #unsubscribe = null;
        #animation;
        #elapsed = 0;
        #active = false;

        constructor(options = {}) {
            const resources = options.resources;
            if (!resources || typeof resources !== "object" ||
                typeof resources.model !== "string" || !resources.model.trim())
                throw new TypeError("Character controller requires resources.model");
            for (const key of ["skeleton", "material", "textures"]) {
                if (typeof resources[key] !== "string" || !resources[key])
                    throw new TypeError("Missing character resource: " + key);
            }
            if (!Array.isArray(resources.animations) || resources.animations.length === 0)
                throw new TypeError("Character controller requires animation resources");
            const animations = resources.animations.map(clip => {
                if (!clip || typeof clip.name !== "string" || !clip.name ||
                    typeof clip.source !== "string" || !clip.source ||
                    typeof clip.clip !== "string" || !clip.clip)
                    throw new TypeError("Invalid character animation descriptor");
                const turn=clip.turn;
                if(turn!==undefined && (!turn ||
                   ![turn.degrees,turn.begin,turn.end,turn.finish].every(Number.isFinite) ||
                   Math.abs(turn.degrees)<15 || Math.abs(turn.degrees)>180 ||
                   turn.begin<0 || turn.end<=turn.begin ||
                   turn.finish<=turn.end || turn.finish>5))
                    throw new TypeError("Invalid authored turn animation metadata");
                return Object.freeze({name:clip.name,source:clip.source,clip:clip.clip,
                    ...(turn?{turn:Object.freeze({...turn})}:{})});
            });
            this.#resources = Object.freeze({
                model: resources.model,
                skeleton: resources.skeleton,
                material: resources.material,
                textures: resources.textures,
                animations: Object.freeze(animations)
            });

            const states = Object.assign({
                idle: "idle", walking: "walk", jumping: "jump", falling: "fall"
            }, options.states || {});
            // Old characters with walk-only clips retain their previous pose.
            states.running ??= states.walking;
            states.sprinting ??= states.running;
            this.#states = Object.freeze(states);
            const names = new Set(animations.map(clip => clip.name));
            if (names.size !== animations.length)
                throw new RangeError("Duplicate character animation names");
            this.#animationNames = names;
            for (const name of Object.values(this.#states)) {
                if (typeof name !== "string" || !names.has(name))
                    throw new RangeError("Undefined character animation state: " + name);
            }

            this.#tuning = Object.freeze(Object.assign({
                walkSpeed: 0.15, teleportSpeed: 35,
                walkToRun: 2.215, runToSprint: 3.695, gaitHysteresis: 0.18,
                airborneSpeed: 0.75, headingSeconds: 0.10
            }, options.tuning || {}));
            for (const [key, value] of Object.entries(this.#tuning)) {
                if (!Number.isFinite(value) || value < 0 ||
                    (key === "teleportSpeed" && value === 0))
                    throw new RangeError("Invalid character movement tuning: " + key);
            }
            if (options.selectAnimation !== undefined &&
                typeof options.selectAnimation !== "function")
                throw new TypeError("selectAnimation must be a function");
            this.#selectAnimation = options.selectAnimation || null;
            this.#hideInFirstPerson = options.hideInFirstPerson !== false;
            if(options.firstPersonArms!==undefined &&
               typeof options.firstPersonArms!=="boolean")
                throw new TypeError("firstPersonArms must be boolean");
            this.#firstPersonArms=options.firstPersonArms===true;
            this.#initialHeading = options.initialHeading === undefined
                ? 0 : options.initialHeading;
            if (!Number.isFinite(this.#initialHeading))
                throw new RangeError("Invalid initial character heading");

            if (options.motionState !== undefined && typeof options.motionState !== "function")
                throw new TypeError("motionState must be a function");
            this.#motionState = options.motionState;
            this.#locomotion = options.locomotion;
            this.#motion = new Endorphin(this.#locomotion, this.#tuning, this.#initialHeading);
            this.#visualHeading=this.#initialHeading;
            this.#turnClips=animations.filter(clip=>clip.turn);
            this.#animation = this.#states.idle;
            Object.freeze(this);
        }

        #sample(dt) {
            const actor = NorthStar.modules.engine.Scene.get(this.#entityIndex);
            if (!actor) throw new Error("Character scene entity no longer exists");
            const position = actor.position;
            const native = this.#motionState?.(this.#entityIndex);
            const matchingPawn = !native?.pawn || String(native.pawn) === String(actor.id);
            const {heading, travelHeading, speed, gait, airborne, state, phase} = this.#motion.sample(position, dt, {
                motion: (matchingPawn ? native : null) ?? this.#eventMotion,
                probeGround: Endorphin.canProbe()
                    ? () => Endorphin.probeSupport(position, this.#entityIndex) : undefined
            });
            const suggested = Endorphin.animationLabel(state, this.#states);
            let next = this.#animationNames.has(suggested)
                ? suggested : Endorphin.animationLabel(gait, this.#states);

            if (this.#selectAnimation) {
                next = this.#selectAnimation({
                    dt, entityIndex: this.#entityIndex, position,
                    heading, speed, moving: gait !== "idle", airborne,
                    animation: this.#animation, elapsed: this.#elapsed,
                    suggested: next
                });
            }
            if (typeof next !== "string" ||
                !this.#animationNames.has(next))
                throw new RangeError("Undeclared project animation: " + next);

            // Endorphin animation-driven orientation, shared by NPC/Pawn.
            // The measured heading is an INTENT, never a free mesh yaw.
            // Turn steps preempt directional gait when the feet must replant.
            const relative=(target)=>Math.atan2(
                Math.sin(target-this.#visualHeading),
                Math.cos(target-this.#visualHeading));
            const animatedState=state===gait && !airborne;
            const projectAction=Boolean(this.#selectAnimation && next!==suggested);
            // Ordinary displacement always travels in the character's
            // LOCAL FORWARD direction, not backwards or sideways because
            // the last authored turn clip is missing/late. The NavMesh/Jolt
            // sampled tangent is authoritative for every NPC and Pawn;
            // camera/look-at controls do not own the locomotion root.
            const movingForward=gait!=="idle" && speed>.05 &&
                Number.isFinite(travelHeading);
            if(movingForward) {
                // Endorphin preserves the measured direction but eases the
                // presentation yaw with a 45-degree maximum lag. Sudden
                // reversals therefore remain forward-facing while 45/90
                // degree turns get visible angular continuity.
                this.#visualHeading=heading;
                this.#turn=null;
            } else if(!animatedState || projectAction || phase==="braking") {
                // A reaction, fall or project-owned action takes precedence.
                this.#turn=null;
            } else {
                if(!this.#turn && dt>0) {
                    const offset=relative(heading);
                    const threshold=gait==="idle"?.95:.48;
                    if(Math.abs(offset)>threshold) {
                        const signed=offset*180/Math.PI;
                        let clip=null,error=Infinity;
                        for(const candidate of this.#turnClips) {
                            const degrees=candidate.turn.degrees;
                            const movingClip=candidate.name.startsWith("turn_move_");
                            if(gait==="idle" && movingClip)continue;
                            const preferred=gait==="sprint"?"run":gait;
                            const priority=gait==="idle"?0:
                                movingClip && candidate.name.endsWith("_"+preferred)?0:
                                movingClip?45:75;
                            const diff=Math.abs(degrees-signed)+priority;
                            if(Math.sign(degrees)===Math.sign(signed) && diff<error) {
                                clip=candidate;error=diff;
                            }
                        }
                        if(clip)
                            this.#turn={clip,from:this.#visualHeading,seconds:0};
                    }
                }
                if(this.#turn) {
                    const turn=this.#turn;
                    turn.seconds+=Math.max(0,dt);
                    const {degrees,begin,end,finish}=turn.clip.turn;
                    const phase=Math.max(0,Math.min(1,
                        (turn.seconds-begin)/(end-begin)));
                    const ease=phase*phase*(3-2*phase);
                    this.#visualHeading=Math.atan2(
                        Math.sin(turn.from+degrees*Math.PI/180*ease),
                        Math.cos(turn.from+degrees*Math.PI/180*ease));
                    next=turn.clip.name;
                    if(turn.seconds>=finish)this.#turn=null;
                } else if(gait!=="idle") {
                    // Maintain proper traversal in any direction when the
                    // angle is small or authored turn clips are unavailable.
                    const delta=relative(heading);
                    const magnitude=Math.abs(delta);
                    const suffix=magnitude>2.25?"backward":
                        magnitude>.90?(delta<0?"strafe_left":"strafe_right"):null;
                    if(suffix) {
                        const role=(gait==="sprint"?"run":gait)+"_"+suffix;
                        const direction=this.#states[role]??role;
                        if(this.#animationNames.has(direction))next=direction;
                    }
                }
            }
            if (next !== this.#animation) {
                this.#animation = next;
                this.#elapsed = 0;
            }
            this.#elapsed += dt;

            if (this.#hideInFirstPerson && NorthStar.modules.engine.Camera.available() &&
                NorthStar.modules.engine.Camera.mode() === "first_person") {
                if(this.#firstPersonArms)
                    NorthStar.character.poseVisual(this.#entityIndex,this.#visualHeading,
                        this.#animation,true);
                else NorthStar.character.hideVisual();
            } else {
                NorthStar.character.poseVisual(this.#entityIndex, this.#visualHeading, this.#animation);
            }
        }

        start(index) {
            if (this.#active)
                throw new Error("Character controller is already started");
            if (!Number.isSafeInteger(index) || index < 0)
                throw new RangeError("Character scene index must be a nonnegative integer");
            const actor = NorthStar.modules.engine.Scene.get(index);
            if (!actor)
                throw new RangeError("Character scene entity does not exist");

            NorthStar.character.loadVisual(this.#resources);
            this.#entityIndex = index;
            this.#active = true;
            this.#motion = new Endorphin(this.#locomotion, this.#tuning, this.#initialHeading);
            this.#visualHeading=this.#initialHeading;
            this.#turn=null;
            this.#animation = this.#states.idle;
            this.#elapsed = 0;
            try {
                const {Character, Events} = NorthStar.modules.engine;
                if (actor.id && Events?.available())
                    this.#unsubscribe = Character.on("action", event => {
                        if (String(event.pawn) !== String(actor.id)) return;
                        this.#eventMotion = {state:event.state, grounded:event.grounded};
                        this.#motion.react(event);
                    });
                this.#sample(0);
            }
            catch (error) {
                this.stop();
                throw error;
            }
        }

        update(dt) {
            if (!this.#active) return;
            if (!Number.isFinite(dt) || dt < 0 || dt > 0.25)
                throw new RangeError("Character update dt must be 0..0.25 seconds");
            this.#sample(dt);
        }

        stop() {
            if (!this.#active) return;
            try { NorthStar.character.clearVisual(); }
            finally {
                this.#unsubscribe?.();
                this.#unsubscribe = null;
                this.#eventMotion = null;
                this.#turn = null;
                this.#active = false;
                this.#entityIndex = -1;
            }
        }

        state() {
            return Object.freeze({
                active: this.#active,
                entityIndex: this.#entityIndex,
                animation: this.#animation,
                heading: this.#visualHeading,
                travelHeading: this.#motion.heading,
                elapsed: this.#elapsed
            });
        }
    }

    NorthStar.character.registerController(CharacterController);
})();
