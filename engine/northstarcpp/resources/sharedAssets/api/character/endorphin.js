    // Motion policy for a single actor. +Z is forward and positive yaw turns toward +X.
    class Endorphin {
        #tuning;
        #position = null;
        #heading;
        #travelHeading;
        #gait = "idle";
        #speed = 0;
        #physicalSpeed = 0;
        #braking = false;
        #airborne = false;
        #state = "idle";
        #fallDistance = 0;
        #impactSpeed = 0;
        #reaction = null;
        #reactionTime = 0;

        constructor(locomotion = {}, tuning = {}, initialHeading = 0) {
            this.#heading = initialHeading;
            this.#travelHeading = initialHeading;
            this.#tuning = {
                movementThreshold: locomotion.movementThreshold ?? tuning.walkSpeed ?? 0.20,
                walkToRun: locomotion.walkToRun ?? tuning.walkToRun ?? 2.215,
                runToSprint: locomotion.runToSprint ?? tuning.runToSprint ?? 3.695,
                hysteresis: locomotion.hysteresis ?? tuning.gaitHysteresis ?? 0.18,
                smoothing: locomotion.smoothingSeconds ?? 0.09,
                turnResponse: tuning.headingSeconds ?? 0.10,
                teleportSpeed: tuning.teleportSpeed ?? 35,
                airborneSpeed: tuning.airborneSpeed ?? 0.75,
                walk: locomotion.walkSpeed ?? 1.48,
                run: locomotion.runSpeed ?? 2.95,
                sprint: locomotion.sprintSpeed ?? 4.44,
                minRate: locomotion.minPlaybackRate ?? 0.65,
                maxRate: locomotion.maxPlaybackRate ?? 1.5
            };
        }

        get heading() { return this.#heading; }

        land({impactSpeed = 0, fallDistance = 0} = {}) {
            // Ignore a transient loss of support at a seam or stair edge.
            if (impactSpeed < 1 && fallDistance < 0.12) return;
            if (impactSpeed >= 7 || fallDistance >= 3) {
                this.#react("landingHard", 0.55);
            } else if (impactSpeed >= 3.5 || fallDistance >= 1) {
                this.#react("landingMedium", 0.40);
            } else {
                this.#react("landingSoft", 0.30);
            }
        }

        react(event) {
            if(!event || typeof event!=="object")return;
            // Animation-only reflex signals. Jolt remains authoritative for
            // contact, impulses, falling and ragdoll activation.
            switch(event.action) {
                case "land":
                    this.land(event);
                    break;
                case "obstacle":
                    if(!this.#reaction)this.#react("obstacleBrace",.32);
                    break;
                case "stumble":
                case "trip":
                    this.#react("obstacleBrace",.55);
                    break;
                case "recover":
                    this.#reaction=null;
                    this.#reactionTime=0;
                    break;
            }
        }

        #react(state, seconds) {
            this.#reaction = state;
            this.#reactionTime = seconds;
        }

        sample(position, dt, {motion = null, probeGround} = {}) {
            const old = this.#position;
            if (!old || dt > 0) this.#position = {...position};
            const tuning = this.#tuning;
            const wasGait=this.#gait;
            let playbackRate = 1;
            let state = this.#state;
            if (old && dt > 0) {
                const measuredX = (position.x - old.x) / dt;
                const vy = (position.y - old.y) / dt;
                const measuredZ = (position.z - old.z) / dt;
                // The native provider supplies world velocity for gameplay,
                // and moving-support-relative velocity for gait/Foot IK.
                // Airborne motion stays in world space.
                const locomotionVelocity=motion?.grounded===false ?
                    motion?.velocity : (motion?.relativeVelocity??motion?.velocity);
                const vx = locomotionVelocity?.x ?? measuredX;
                const vz = locomotionVelocity?.z ?? measuredZ;
                const speed = Math.hypot(vx, vz);
                const displacementSpeed = Math.hypot(measuredX, vy, measuredZ);
                const discontinuity = !(displacementSpeed <= tuning.teleportSpeed) ||
                    !(speed <= tuning.teleportSpeed);
                if (discontinuity) {
                    this.#speed = 0;
                    this.#travelHeading = this.#heading;
                    this.#physicalSpeed = 0;
                    this.#braking = false;
                    this.#gait = "idle";
                    this.#airborne = false;
                    this.#fallDistance = this.#impactSpeed = 0;
                    this.#react(null, 0);
                    state = "idle";
                } else {
                    const moving = speed >= tuning.movementThreshold *
                        (this.#gait === "idle" ? 1.2 : 0.8);
                    const alpha = tuning.smoothing > 0 && this.#gait !== "idle"
                        ? 1 - Math.exp(-dt / tuning.smoothing) : 1;
                    this.#speed += (speed - this.#speed) * alpha;
                    if (moving) {
                        const wanted = Math.atan2(vx, vz);
                        // Use the measured tangent for selecting authored
                        // directional/turn clips. Presentation heading can
                        // still be smoothed without causing two 45-degree
                        // steps for one real 90-degree change.
                        this.#travelHeading = wanted;
                        const delta = Endorphin.#wrap(wanted - this.#heading);
                        // Large direction changes start from the new leading side.
                        // Only the last 45 degrees are blended, so the body never leads backwards.
                        const settle = tuning.turnResponse > 0 && this.#gait !== "idle"
                            ? delta * Math.exp(-dt / tuning.turnResponse) : 0;
                        this.#heading = Endorphin.#wrap(wanted -
                            Math.max(-Math.PI / 4, Math.min(Math.PI / 4, settle)));
                    }
                    // Use the actual Jolt travel speed for gait transitions.
                    // A smoothed sprint value must not keep playing sprint
                    // steps while the body is almost stationary.
                    this.#gait = this.#classifyGait(moving, speed);
                    const vertical = this.#airborne || Math.abs(vy) > tuning.airborneSpeed;
                    const grounded = motion?.grounded ??
                        (!vertical || (probeGround ? probeGround() : vy === 0));
                    if (!grounded) {
                        this.#react(null, 0);
                        this.#fallDistance += Math.max(0, old.y - position.y);
                        this.#impactSpeed = Math.max(this.#impactSpeed, -vy);
                    } else if (motion?.landed && this.#airborne) {
                        this.land(motion);
                    } else if (this.#airborne && !motion) {
                        this.land({impactSpeed: this.#impactSpeed, fallDistance: this.#fallDistance});
                    }
                    // Detect the physical deceleration phase from Jolt's
                    // sampled velocity, not from input or a visual timer.
                    this.#braking = grounded && speed > .30 &&
                        this.#physicalSpeed > speed + .04 &&
                        (this.#physicalSpeed - speed) / dt > 2.2;
                    this.#physicalSpeed = speed;
                    if (grounded) this.#fallDistance = this.#impactSpeed = 0;
                    this.#airborne = !grounded;
                    state = grounded ?
                        (this.#reaction ??
                         (motion?.crouched && this.#gait==="idle"
                            ? "crouchIdle":this.#gait)) :
                        (motion ? motion.state === "jumping" : vy > 0.20)
                            ? "jumping" : "falling";
                    this.#reactionTime = Math.max(0, this.#reactionTime - dt);
                    if (!this.#reactionTime) this.#reaction = null;
                }
            }
            if (this.#gait !== "idle") {
                // Gait cadence must follow actual displacement. The fixed
                // 0.65x floor previously made feet run while Jolt slowed.
                playbackRate = Math.max(.32, Math.min(tuning.maxRate,
                    this.#physicalSpeed / Math.max(tuning[this.#gait], 0.1)));
            }
            this.#state = state;
            // Separating the motion phase from the selected animation lets
            // gameplay distinguish starting, braking, recovery and airborne
            // states without mutating the physics transform.
            const phase=this.#airborne?(state==="jumping"?"takeoff":"airborne"):
                this.#reaction?"reacting":
                this.#gait==="idle"?(wasGait==="idle"?"idle":"stopping"):
                this.#braking?"braking":
                wasGait==="idle"?"starting":"moving";
            return {state,gait:this.#gait,phase,heading:this.#heading,
                travelHeading:this.#travelHeading,
                direction:{x:Math.sin(this.#heading),z:Math.cos(this.#heading)},
                speed:this.#physicalSpeed,airborne:this.#airborne,playbackRate};
        }

        #classifyGait(moving, speed) {
            if (!moving) return "idle";
            const {hysteresis, walkToRun, runToSprint} = this.#tuning;
            if (speed >= runToSprint + (this.#gait === "sprint" ? -hysteresis : hysteresis))
                return "sprint";
            if (speed >= walkToRun + (this.#gait === "run" || this.#gait === "sprint"
                ? -hysteresis : hysteresis)) return "run";
            return "walk";
        }

        static #wrap(angle) { return Math.atan2(Math.sin(angle), Math.cos(angle)); }

        static canProbe() {
            return typeof engine !== "undefined" &&
                typeof engine.physics?.queries?.sweepSphere === "function";
        }

        static probeSupport(position, index) {
            const {x, y, z} = position;
            const hit = Physics.sweepSphere({x, y: y + 0.15, z},
                {x, y: y - 0.25, z}, 0.10, index);
            return hit?.normal?.y >= 0.55 || (y >= -0.10 && y <= 0.13);
        }

        static #labels = {
                idle: ["idle", "idle"], walk: ["walking", "walk"],
                run: ["running", "run"], sprint: ["sprinting", "sprint"],
                jumping: ["jumping", "jump"], falling: ["falling", "fall"],
                landingSoft: ["landingSoft", "land_soft"],
                landingMedium: ["landingMedium", "land_medium"],
                landingHard: ["landingHard", "land_hard"],
                obstacleBrace: ["obstacleBrace", "obstacle_brace"],
                crouchIdle: ["crouchIdle", "crouch_idle"]
        };

        static animationLabel(state, states) {
            const [key, fallback] = Endorphin.#labels[state];
            return states?.[key] ?? fallback;
        }
    }

