"use strict";
// Exercise the canonical JS modules directly, including native-host failures.
// These tests do not claim to validate native V8, rendering, or physics.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const apiRoot = path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api");
const source = ["core/contracts.js", "events/events.js", "core/time.js"]
    .map(file => fs.readFileSync(path.join(apiRoot, file), "utf8"))
    .join("\n");

function fixture({failDispose = [], failStop = false, eagerEvent = "",
                  useOff = false, failLogger = false} = {}) {
    const listeners = new Map();
    const disposed = [];
    const engine = {
        on(name, callback) {
            if (failStop && name === "stop")
                throw new Error("original stop registration failure");
            let callbacks = listeners.get(name);
            if (!callbacks) listeners.set(name, callbacks = new Set());
            callbacks.add(callback);
            if (name === eagerEvent) callback();
            if (useOff) return;
            return () => {
                disposed.push(name);
                if (failDispose.includes(name))
                    throw new Error("native unsubscribe failed: " + name);
                engine.off(name, callback);
            };
        },
        off(name, callback) {
            const callbacks = listeners.get(name);
            if (!callbacks) return;
            callbacks.delete(callback);
            if (!callbacks.size) listeners.delete(name);
        },
        emit(name, value) {
            for (const callback of [...(listeners.get(name) ?? [])])
                callback.call(engine, value);
        }
    };
    const context = vm.createContext({engine, Logger: {warn() {
        if (failLogger) throw new Error("logger failed");
    }}});
    vm.runInContext(source, context, {filename: "canonical-event-timer-api.js"});
    const sdk = vm.runInContext("({Events, Time, Scheduler})", context);
    return {sdk, engine, listeners, disposed};
}

let passed = 0, failed = 0;
function test(name, run) {
    try { run(); passed++; }
    catch (error) {
        failed++;
        console.error("FAIL " + name + ": " + error.stack);
    }
}

test("scope drains listeners after a native unsubscribe failure", () => {
    const {sdk: {Events}, engine, listeners, disposed} = fixture({failDispose: ["first"]});
    const scope = Events.scope();
    let calls = 0;
    const unsubscribe = scope.on("first", () => calls++);
    scope.on("second", () => calls++);
    assert.throws(() => scope.dispose(), /native unsubscribe failed: first/);
    assert.deepEqual(disposed, ["first", "second"]);
    assert.equal(Events.stats().subscribers, 0);
    assert.equal(listeners.has("second"), false);
    // A broken host may retain the callback; the SDK must still deactivate it.
    engine.emit("first");
    engine.emit("second");
    assert.equal(calls, 0);
    assert.equal(unsubscribe(), false);
    assert.doesNotThrow(() => scope.dispose());
});

test("scope disposal during eager registration cannot leak a listener", () => {
    const {sdk: {Events}, listeners} = fixture({eagerEvent: "ready"});
    const scope = Events.scope();
    const unsubscribe = scope.on("ready", () => scope.dispose());
    assert.equal(Events.stats().subscribers, 0);
    assert.equal(listeners.size, 0);
    assert.equal(unsubscribe(), false);
    assert.throws(() => scope.on("later", () => {}), /disposed/);
});

test("off drains duplicate subscriptions before reporting native failure", () => {
    const {sdk: {Events}, engine, disposed} = fixture({failDispose: ["duplicate"]});
    let calls = 0;
    const handler = () => calls++;
    Events.on("duplicate", handler);
    Events.on("duplicate", handler);
    assert.throws(() => Events.off("duplicate", handler), /native unsubscribe failed/);
    assert.deepEqual(disposed, ["duplicate", "duplicate"]);
    assert.equal(Events.stats().subscribers, 0);
    engine.emit("duplicate");
    assert.equal(calls, 0);
});

test("valid prototype-like event names retain accurate statistics", () => {
    const {sdk: {Events}} = fixture();
    const unsubscribe = Events.on("__proto__", () => {});
    assert.equal(Events.stats().subscribers, 1);
    assert.equal(Events.stats().byEvent.__proto__, 1);
    assert.equal(Object.hasOwn(Events.stats().byEvent, "__proto__"), true);
    unsubscribe();
    assert.equal(Events.stats().subscribers, 0);
});

test("registration errors deactivate callbacks and preserve the original error", () => {
    const {sdk: {Events}, engine, listeners} = fixture({eagerEvent: "ready"});
    let calls = 0;
    assert.throws(() => Events.on("ready", () => {
        calls++;
        throw new Error("original handler failure");
    }), /original handler failure/);
    assert.equal(Events.stats().subscribers, 0);
    assert.equal(listeners.size, 0);
    engine.emit("ready");
    assert.equal(calls, 1);
});

test("once is safe under eager delivery and recursive emit", () => {
    const {sdk: {Events}, engine, listeners} = fixture({eagerEvent: "ready"});
    let calls = 0;
    const unsubscribe = Events.once("ready", () => {
        calls++;
        engine.emit("ready");
    });
    assert.equal(calls, 1);
    assert.equal(listeners.size, 0);
    assert.equal(unsubscribe(), false);
});

test("off fallback preserves callback arguments and native receiver", () => {
    const {sdk: {Events}, engine, listeners} = fixture({useOff: true});
    let received;
    const unsubscribe = Events.on("value", function(value) {
        assert.equal(this, engine);
        received = value;
    });
    engine.emit("value", 42);
    assert.equal(received, 42);
    assert.equal(unsubscribe(), true);
    assert.equal(unsubscribe(), false);
    assert.equal(listeners.size, 0);
});

test("time teardown drains both subscriptions and resets delta after errors", () => {
    const {sdk: {Events, Time}, engine, disposed} = fixture({failDispose: ["update"]});
    Time.attach();
    engine.emit("update", .25);
    assert.equal(Time.delta, .25);
    assert.throws(() => Time.detach(), /native unsubscribe failed: update/);
    assert.deepEqual(disposed, ["update", "stop"]);
    assert.equal(Events.stats().subscribers, 0);
    assert.equal(Time.delta, 0);
    engine.emit("update", .5);
    assert.equal(Time.delta, 0);
    assert.equal(Time.frame, 1);
});

test("time registration rollback retains the original registration error", () => {
    const {sdk: {Events, Time}, engine} = fixture({failStop: true, failDispose: ["update"]});
    assert.throws(() => Time.attach(), /original stop registration failure/);
    assert.equal(Events.stats().subscribers, 0);
    engine.emit("update", .5);
    assert.equal(Time.delta, 0);
});

test("eager stop during time attachment cannot publish dead ownership", () => {
    const {sdk: {Events, Time}, listeners} = fixture({eagerEvent: "stop"});
    assert.throws(() => Time.attach(), /stopped.*attaching/i);
    assert.equal(Events.stats().subscribers, 0);
    assert.equal(listeners.size, 0);
});

test("shared clock subscriptions are retained until the final release", () => {
    const {sdk: {Events, Time}, engine, listeners} = fixture();
    Time.attach();
    Time.attach();
    assert.equal(Events.stats().subscribers, 2);
    Time.release();
    engine.emit("update", .25);
    assert.equal(Time.frame, 1);
    Time.release();
    assert.equal(listeners.size, 0);
    assert.equal(Time.delta, 0);
});

test("clock release tokens are idempotent and bound to their attachment generation", () => {
    const {sdk: {Events, Time}, engine, listeners} = fixture();
    const releaseOldFirst = Time.attach();
    const releaseOldSecond = Time.attach();
    assert.equal(typeof releaseOldFirst, "function");
    engine.emit("stop");
    const releaseNew = Time.attach();
    assert.equal(releaseOldFirst(), false);
    assert.equal(releaseOldSecond(), false);
    assert.equal(Events.stats().subscribers, 2);
    engine.emit("update", .25);
    assert.equal(Time.delta, .25);
    assert.equal(Time.frame, 1);
    assert.equal(releaseNew(), true);
    assert.equal(releaseNew(), false);
    assert.equal(listeners.size, 0);
});

test("shared release tokens cannot consume another active client's ownership", () => {
    const {sdk: {Time}, engine, listeners} = fixture();
    const releaseFirst = Time.attach(), releaseSecond = Time.attach();
    assert.equal(releaseFirst(), true);
    assert.equal(releaseFirst(), false);
    engine.emit("update", .5);
    assert.equal(Time.delta, .5);
    assert.equal(releaseSecond(), true);
    assert.equal(listeners.size, 0);
});

test("automatic clock cleanup failure cannot block later native stop listeners", () => {
    const {sdk: {Events, Time}, engine} = fixture({failDispose: ["update"], failLogger: true});
    const release = Time.attach();
    let stops = 0;
    const unsubscribe = Events.on("stop", () => stops++);
    assert.doesNotThrow(() => engine.emit("stop"));
    assert.equal(stops, 1);
    assert.equal(Time.delta, 0);
    assert.equal(release(), false);
    unsubscribe();
    assert.equal(Events.stats().subscribers, 0);
});

test("long simulation hitches keep timers alive with bounded catch-up", () => {
    const {sdk: {Scheduler}} = fixture();
    const scheduler = new Scheduler();
    let repeated = 0, once = 0;
    scheduler.every(.1, () => repeated++);
    scheduler.after(.1, () => once++);
    scheduler.update(2.5);
    assert.equal(repeated, 8);
    assert.equal(once, 1);
    assert.equal(scheduler.pending, 1);
    scheduler.update(.1);
    assert.equal(repeated, 9);
    assert.throws(() => scheduler.update(Infinity), /finite number/);
    assert.throws(() => scheduler.update(-1), /finite number/);
});

test("recursive scheduler updates cannot advance the current tick twice", () => {
    const {sdk: {Scheduler}} = fixture();
    const scheduler = new Scheduler();
    let calls = 0;
    scheduler.every(.5, () => {
        calls++;
        if (calls < 3) scheduler.update(.5);
    });
    scheduler.update(.5);
    assert.equal(calls, 1);
    scheduler.update(.5);
    assert.equal(calls, 2);
});

test("failed tasks are cancelled even when their error reporter throws", () => {
    const {sdk: {Scheduler}} = fixture();
    const scheduler = new Scheduler(() => { throw new Error("reporter failed"); });
    scheduler.every(.1, () => { throw new Error("callback failed"); });
    assert.throws(() => scheduler.update(.1), /reporter failed/);
    assert.equal(scheduler.pending, 0);
    let calls = 0;
    scheduler.after(0, () => calls++);
    scheduler.update(0);
    assert.equal(calls, 1);
});

test("cancellation and additions during a tick respect task ownership", () => {
    const {sdk: {Scheduler}} = fixture();
    const scheduler = new Scheduler();
    const seen = [];
    const recurring = scheduler.every(.1, () => {
        seen.push("repeat");
        recurring.cancel();
        scheduler.after(0, () => seen.push("added"));
    });
    scheduler.update(1);
    assert.deepEqual(seen, ["repeat"]);
    assert.equal(recurring.cancel(), false);
    scheduler.update(0);
    assert.deepEqual(seen, ["repeat", "added"]);
    scheduler.after(0, () => scheduler.dispose());
    scheduler.after(0, () => seen.push("disposed"));
    scheduler.update(0);
    assert.deepEqual(seen, ["repeat", "added"]);
    assert.equal(scheduler.pending, 0);
});

console.log(`Event/timer regressions: ${passed} passed, ${failed} failed`);
if (failed) process.exitCode = 1;
