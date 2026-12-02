    class EventScope {
        #subscriptions = new Set();
        #disposed = false;

        on(name, handler) {
            if (this.#disposed)
                throw new Error("Event scope has already been disposed");
            const unsubscribe = Events.on(name, handler);
            let active = true;
            const dispose = () => {
                if (!active) return false;
                active = false;
                this.#subscriptions.delete(dispose);
                return unsubscribe();
            };
            // A native provider can synchronously deliver a buffered event
            // whose callback disposes this scope before on() returns.
            if (this.#disposed) dispose();
            else this.#subscriptions.add(dispose);
            return dispose;
        }

        dispose() {
            if (this.#disposed) return;
            this.#disposed = true;
            const subscriptions = [...this.#subscriptions];
            this.#subscriptions.clear();
            let failed = false, failure;
            for (const unsubscribe of subscriptions) {
                try { unsubscribe(); }
                catch (error) {
                    if (!failed) { failed = true; failure = error; }
                }
            }
            if (failed) throw failure;
        }
    }

    class Events {
        /** Native event availability is owned by the Events adapter. */
        static available() { return typeof engine.on === "function"; }
        static #contracts = new Map();
        static #subscriptions = new Map();
        static #emitted = new Map();
        static #recent = [];
        static #sequence = 0;
        static #validateName(name) {
            if (typeof name !== "string" ||
                !/^[a-zA-Z_][a-zA-Z0-9_.:-]{0,95}$/.test(name))
                throw new TypeError("Invalid event identifier");
        }

        static define(name, validator = null) {
            Events.#validateName(name);
            if (validator !== null && typeof validator !== "function")
                throw new TypeError("Validator must be a function");
            if (Events.#contracts.size >= 256)
                throw new RangeError("Too many event contracts");
            if (Events.#contracts.has(name))
                throw new Error("Event already declared: " + name);
            Events.#contracts.set(name, validator);
        }

        static on(name, handler) {
            Events.#validateName(name);
            if (typeof handler !== "function")
                throw new TypeError("Event listener must be a function");
            let active = true;
            // Even a failing native unsubscribe must not execute a disposed
            // script through a callback retained by the host.
            const listener = function(...args) {
                if (active) return handler.apply(this, args);
            };
            let nativeDispose;
            try { nativeDispose = engine.on(name, listener); }
            catch (error) {
                active = false;
                // Registration can throw after eager delivery of a callback.
                // Preserve that original error while undoing native ownership.
                try {
                    if (typeof engine.off === "function") engine.off(name, listener);
                } catch (_) {}
                throw error;
            }
            let records = Events.#subscriptions.get(name);
            if (!records) {
                records = new Map();
                Events.#subscriptions.set(name, records);
            }
            const dispose = () => {
                if (!active) return false;
                active = false;
                try {
                    if (typeof nativeDispose === "function") nativeDispose();
                    else if (typeof engine.off === "function") engine.off(name, listener);
                } finally {
                    // A failing native disposer must not corrupt JS bookkeeping.
                    records.delete(dispose);
                    if (!records.size) Events.#subscriptions.delete(name);
                }
                return true;
            };
            records.set(dispose, handler);
            return dispose;
        }
        static off(name, handler) {
            Events.#validateName(name);
            const records = Events.#subscriptions.get(name);
            if (!records) return false;
            let removed = false;
            let failed = false, failure;
            for (const [dispose, callback] of [...records]) {
                if (callback !== handler) continue;
                try { removed = dispose() || removed; }
                catch (error) {
                    if (!failed) { failed = true; failure = error; }
                }
            }
            if (failed) throw failure;
            return removed;
        }
        static emit(name, payload = null) {
            Events.#validateName(name);
            const validate = Events.#contracts.get(name);
            if (validate && !validate(payload))
                throw new TypeError("Invalid event payload: " + name);
            const result = engine.emit(name, payload);
            // Only events published through Events.emit are recorded;
            // raw native "start"/"update" signals bypass this lightweight log.
            if (Events.#emitted.size < 256 || Events.#emitted.has(name))
                Events.#emitted.set(name, (Events.#emitted.get(name) || 0) + 1);
            Events.#recent.push(Object.freeze({sequence: ++Events.#sequence, name}));
            if (Events.#recent.length > 64) Events.#recent.shift();
            return result;
        }

        static #pending = [];
        static #dispatchIndex = 0;
        static #flushing = false;

        static enqueue(name, payload = null, priority = 0) {
            Events.#validateName(name);
            if (!Number.isSafeInteger(priority))
                throw new TypeError("Event priority must be a safe integer");
            if (Events.#pending.length - Events.#dispatchIndex >= 256)
                return false;
            Events.#pending.push({name, payload, priority});
            return true;
        }

        static flush(limit = 256) {
            if (!Number.isSafeInteger(limit) || limit < 1 || limit > 256)
                throw new RangeError("Event dispatch limit must be 1..256");
            if (Events.#flushing) return 0;
            const pending = Events.#pending;
            const count = Math.min(limit, pending.length);
            // Stable sort preserves arrival order within each priority.
            pending.sort((a, b) => b.priority - a.priority);
            Events.#flushing = true;
            try {
                while (Events.#dispatchIndex < count) {
                    const event = pending[Events.#dispatchIndex++];
                    Events.emit(event.name, event.payload);
                }
                return count;
            } finally {
                // A throwing listener may already have delivered side effects.
                // Consume that event and retain everything still awaiting dispatch.
                pending.splice(0, Events.#dispatchIndex);
                Events.#dispatchIndex = 0;
                Events.#flushing = false;
            }
        }

        static scope() { return new EventScope(); }

        static stats() {
            const subscriptions = Object.fromEntries(
                [...Events.#subscriptions].map(([name, records]) => [name, records.size]));
            return Object.freeze({
                declared: Events.#contracts.size,
                emitted: Events.#sequence,
                emittedByEvent: Object.freeze(
                    Object.fromEntries(Events.#emitted)),
                subscribers: Object.values(subscriptions).reduce(
                    (sum, count) => sum + count, 0),
                byEvent: Object.freeze(subscriptions)
            });
        }
        static history(limit = 32) {
            if (!Number.isSafeInteger(limit) || limit < 1 || limit > 64)
                throw new RangeError("Event history limit must be 1..64");
            return Object.freeze(Events.#recent.slice(-limit));
        }

        static once(name, handler) {
            if (typeof handler !== "function")
                throw new TypeError("Event listener must be a function");
            // Native providers may synchronously deliver a queued event while
            // registering. Mark it consumed even before on() returns a handle.
            let fired = false;
            let unsubscribe = null;
            const dispose = Events.on(name, value => {
                if (fired) return;
                fired = true;
                unsubscribe?.();
                handler(value);
            });
            unsubscribe = dispose;
            if (fired) dispose();
            return dispose;
        }
    }
