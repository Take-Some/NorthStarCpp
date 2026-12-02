    // Simulation-clock observations. Does not pretend to control native
    // physics/render time scale; all clock values come from engine update dt.
    class Time {
        static #delta = 0;
        static #elapsed = 0;
        static #frame = 0;
        static #disposeUpdate = null;
        static #disposeStop = null;
        static #clients = 0;
        static #attaching = false;
        static #generation = {};

        static #retain() {
            const generation = Time.#generation;
            Time.#clients++;
            let active = true;
            return () => {
                if (!active) return false;
                active = false;
                // A stop can be followed by a new attachment before all old
                // scripts finish teardown. Old releases cannot own that clock.
                if (generation !== Time.#generation) return false;
                Time.release();
                return true;
            };
        }

        static attach() {
            if (!Events.available())
                throw new Error("Game update event provider unavailable");
            if (Time.#attaching)
                throw new Error("Simulation clock is already attaching");
            if (Time.#disposeUpdate) return Time.#retain();
            // Register both native subscriptions before publishing ownership.
            // A failure to register "stop" must not leak "update" or clients.
            Time.#attaching = true;
            let update = null, stop = null, stopped = false;
            try {
                update = Events.on("update", dt => {
                    if (typeof dt !== "number" || !Number.isFinite(dt) || dt < 0)
                        return;
                    Time.#delta = dt;
                    Time.#elapsed += dt;
                    Time.#frame++;
                });
                stop = Events.on("stop", () => {
                    stopped = true;
                    // Native event dispatch is fail-fast. Report automatic
                    // teardown failures without skipping other scripts' stop.
                    try { Time.detach(); }
                    catch (error) {
                        try { Logger.warn("[engine.time] stop cleanup: " + String(error)); }
                        catch (_) {}
                    }
                });
                if (stopped)
                    throw new Error("Game stopped while attaching simulation clock");
                Time.#disposeUpdate = update;
                Time.#disposeStop = stop;
                return Time.#retain();
            } catch (error) {
                Time.#delta = 0;
                // Cleanup errors must not hide the registration failure.
                try { update?.(); } catch (_) {}
                try { stop?.(); } catch (_) {}
                throw error;
            } finally {
                Time.#attaching = false;
            }
        }
        static release() {
            if (Time.#clients>0)Time.#clients--;
            if (Time.#clients===0)Time.detach();
        }
        static detach() {
            Time.#generation={};
            Time.#clients=0;
            const update=Time.#disposeUpdate, stop=Time.#disposeStop;
            Time.#disposeUpdate=Time.#disposeStop=null;
            Time.#delta=0;
            let failed=false, failure;
            for (const dispose of [update,stop]) {
                try { dispose?.(); }
                catch (error) {
                    if (!failed) { failed=true; failure=error; }
                }
            }
            if (failed) throw failure;
        }
        static get delta() { return Time.#delta; }
        static get elapsed() { return Time.#elapsed; }
        static get frame() { return Time.#frame; }
    }

    class ScheduledTask {
        #cancel;
        constructor(cancel) {
            this.#cancel = cancel;
            Object.freeze(this);
        }
        cancel() { return this.#cancel(); }
    }

    // Script-owned deterministic timers. No JS setTimeout, OS wall clock,
    // or unrelated global update subscriptions per scheduled callback.
    class Scheduler {
        #tasks = new Set();
        #disposed = false;
        #updating = false;
        #error;
        constructor(onError = error => Logger.warn(
            "[engine.scheduler] " + String(error))) {
            if (typeof onError !== "function")
                throw new TypeError("Scheduler error handler must be callable");
            this.#error=onError;
        }
        #add(seconds, callback, repeating) {
            if (this.#disposed) throw new Error("Scheduler was disposed");
            Contracts.number(seconds,"Timer duration",repeating?1e-6:0,86400);
            if (typeof callback !== "function")
                throw new TypeError("Scheduled callback must be a function");
            if (this.#tasks.size >= 1024)
                throw new RangeError("Scheduler task limit exceeded");
            const record={remaining:seconds,period:seconds,callback,repeating};
            this.#tasks.add(record);
            let active=true;
            return new ScheduledTask(()=>{
                if (!active) return false;
                active=false;
                return this.#tasks.delete(record);
            });
        }
        after(seconds, callback) { return this.#add(seconds,callback,false); }
        every(seconds, callback) { return this.#add(seconds,callback,true); }
        update(dt) {
            if (this.#disposed) return;
            Contracts.number(dt,"Scheduler dt",0);
            if (this.#updating) return;
            // Bound catch-up work to avoid a stall after a hitch. Each task
            // can fire at most 8 times in one engine frame, even after dt>1s.
            this.#updating=true;
            try {
                for (const task of [...this.#tasks]) {
                    if (!this.#tasks.has(task)) continue;
                    task.remaining -= dt;
                    for (let fired=0; task.remaining<=0 && fired<8; ++fired) {
                        if (!task.repeating) this.#tasks.delete(task);
                        else task.remaining += task.period;
                        try { task.callback(); }
                        catch (error) {
                            this.#tasks.delete(task);
                            this.#error(error);
                        }
                        if (!this.#tasks.has(task)) break;
                    }
                    if (task.repeating && task.remaining<=0)
                        task.remaining=task.period;
                }
            } finally {
                this.#updating=false;
            }
        }
        get pending() { return this.#tasks.size; }
        dispose() {
            if (this.#disposed) return false;
            this.#disposed=true;
            this.#tasks.clear();
            return true;
        }
    }
