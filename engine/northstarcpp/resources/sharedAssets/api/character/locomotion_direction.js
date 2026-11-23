    // A small independent, hysteretic 8-way locomotion pose selector.
    // Animation direction is expressed in the character's local frame;
    // the actual world trajectory is always owned by Jolt.
    // Source YCD forward, 45-degree, 90-degree and backward loops are
    // chosen without oscillating between clips near angular boundaries.
    class LocomotionDirectionSelector {
        #sector = 0;
        #side = 0;

        reset() {
            this.#sector = 0;
            this.#side = 0;
        }

        get sector() { return this.#sector; }

        select(gait, travelHeading, bodyHeading, states, animations) {
            if (gait === "idle" || !Number.isFinite(travelHeading) ||
                !Number.isFinite(bodyHeading)) {
                this.reset();
                return null;
            }
            const angle = Math.atan2(
                Math.sin(travelHeading - bodyHeading),
                Math.cos(travelHeading - bodyHeading));
            const magnitude = Math.abs(angle);
            // Sector boundaries: 0 / 45 / 90 / 180 degrees.
            // The 7-degree dead-band avoids swapping the entire YCD pose
            // every frame while a moving character adjusts its heading.
            const edges = [Math.PI / 8, 3 * Math.PI / 8, 3 * Math.PI / 4];
            const hysteresis = .12;
            let sector = this.#sector;
            while (sector < 3 && magnitude > edges[sector] + hysteresis) sector++;
            while (sector > 0 && magnitude < edges[sector - 1] - hysteresis) sector--;
            if (!sector) {
                this.#sector = this.#side = 0;
                return null; // the authored forward loop is used
            }
            const side = angle < 0 ? -1 : 1;
            // A sign switch through a near-forward heading must not
            // instantly replace left-foot with right-foot strafe.
            if (sector < 3 && this.#side && side !== this.#side &&
                magnitude < edges[0] + hysteresis) {
                this.#sector = this.#side = 0;
                return null;
            }
            this.#sector = sector;
            this.#side = sector === 3 ? 0 : side;
            const gaitRole = gait === "sprint" ? "run" : gait;
            const suffix = sector === 3 ? "_backward" :
                sector === 2 ? (side < 0 ? "_strafe_left" : "_strafe_right") :
                (side < 0 ? "_diagonal_left" : "_diagonal_right");
            const role = gaitRole + suffix;
            const clip = animations.get(states?.[role] ?? role);
            // Unavailable diagonal/backward assets never stall locomotion:
            // native gait fallback continues using the same Jolt velocity.
            if (clip) return clip;
            this.reset();
            return null;
        }
    }
