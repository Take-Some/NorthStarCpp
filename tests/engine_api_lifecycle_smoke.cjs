"use strict";
// Native bindings are mocked deliberately: checks the JS SDK contract, not
// GPU, Jolt, Qt, V8 ABI, or native scheduler integration.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const bootstrap = fs.readFileSync(path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js"), "utf8");

function fixture({failStop=false, eagerEvent=""}={}) {
    const listeners = new Map();
    const engine = {
        on(name, callback) {
            if (failStop && name === "stop")
                throw new Error("forced native stop subscription failure");
            let set = listeners.get(name);
            if (!set) listeners.set(name, set = new Set());
            set.add(callback);
            if (name === eagerEvent) callback({value:"queued"});
            return () => {
                set.delete(callback);
                if (!set.size) listeners.delete(name);
            };
        },
        off(name, callback) {
            const set = listeners.get(name);
            if (!set) return;
            set.delete(callback);
            if (!set.size) listeners.delete(name);
        },
        emit(name, value) {
            for (const fn of [...(listeners.get(name) ?? [])]) fn(value);
        }
    };
    // Install the test host after bootstrap to isolate lifecycle subscriptions.
    const host = {};
    const context = vm.createContext({engine:host});
    vm.runInContext(bootstrap, context, {filename:"northstar/bootstrap.js"});
    Object.assign(host, engine);
    return {engine, listeners, sdk:vm.runInContext("NorthStar",context).modules.engine};
}

// Deferred events share the ordinary listener and payload-validation path.
{
    const {sdk:{Events}} = fixture();
    const seen = [];
    Events.on("sample", value => {
        seen.push(value);
        if (value === "first") {
            Events.enqueue("sample", "nested", 20);
            assert.equal(Events.flush(), 0);
        }
        if (value === "throws") throw new Error("listener failed");
    });
    Events.enqueue("sample", "low");
    Events.enqueue("sample", "first", 5);
    Events.enqueue("sample", "second", 5);
    assert.equal(Events.flush(2), 2);
    assert.deepEqual(seen, ["first", "second"]);
    Events.enqueue("sample", "throws", 10);
    assert.throws(() => Events.flush(), /listener failed/);
    assert.equal(Events.flush(), 1);
    assert.deepEqual(seen, ["first", "second", "nested", "throws", "low"]);
    for (let i=0;i<256;++i) assert.equal(Events.enqueue("sample", i), true);
    assert.equal(Events.enqueue("sample", "overflow"), false);
    assert.equal(Events.flush(), 256);
    Events.define("checked", value => value === 7);
    Events.enqueue("checked", 8);
    assert.throws(() => Events.flush(), /Invalid event payload/);
    assert.equal(Events.flush(), 0);
}

// Failure during the *second* native registration cannot leave an update
// subscription or client reference behind.
{
    const {sdk,listeners} = fixture({failStop:true});
    assert.throws(() => sdk.Time.attach(), /forced native/);
    assert.equal(sdk.Events.stats().subscribers, 0);
    assert.equal(listeners.size, 0);
    assert.equal(sdk.Time.delta, 0);
}

// A host may deliver a buffered event before returning a registration token.
{
    const {sdk,engine,listeners} = fixture({eagerEvent:"queued"});
    let calls = 0;
    const unsubscribe = sdk.Events.once("queued", ({value}) => {
        assert.equal(value, "queued");
        calls++;
    });
    assert.equal(calls, 1);
    assert.equal(sdk.Events.stats().subscribers, 0);
    assert.equal(listeners.size, 0);
    engine.emit("queued", {value:"again"});
    assert.equal(calls, 1);
    assert.equal(unsubscribe(), false);
}

// Script ownership, update/delta, scheduler, and teardown of all native
// subscriptions must be coherent across multiple script instances.
{
    const {sdk,engine,listeners} = fixture();
    const updates = [];
    let starts=0, stops=0, destroys=0, timers=0;
    class Example extends sdk.Script {
        start() { starts++; }
        update(dt) { updates.push(dt); }
        stop() { stops++; }
        onDestroy() { destroys++; }
    }
    const first = new Example().install();
    const second = new Example().install();
    first.after(.05, () => timers++);
    engine.emit("start");
    engine.emit("update", .125);
    assert.equal(starts, 2);
    assert.equal(timers, 1);
    assert.deepEqual(updates, [.125,.125]);
    assert.equal(sdk.Time.delta, .125);
    assert.equal(sdk.Time.frame, 1);
    first.uninstall();
    assert.equal(destroys, 1);
    engine.emit("update", .25);
    assert.equal(sdk.Time.frame, 2);
    assert.equal(updates.length, 3);
    engine.emit("stop");
    assert.equal(stops, 1);
    assert.equal(destroys, 2);
    assert.equal(sdk.Events.stats().subscribers, 0);
    assert.equal(listeners.size, 0);
    assert.equal(sdk.Time.delta, 0);
    assert.equal(second.installed, false);
}

// If scope construction fails, Time.attach's reference and subscriptions
// must be rolled back before propagating the original error.
{
    const {sdk,listeners} = fixture();
    const scope = sdk.Events.scope;
    sdk.Events.scope = () => { throw new Error("forced scope failure"); };
    try {
        assert.throws(() => new sdk.Script().install(), /forced scope failure/);
        assert.equal(sdk.Events.stats().subscribers, 0);
        assert.equal(listeners.size, 0);
    } finally { sdk.Events.scope = scope; }
}

// GPU shader material refactor preserves the public facade, validation,
// deterministic payload and listener teardown (with a mock UI document).
{
    const {sdk} = fixture();
    const callbacks = new Map(), changes=[];
    let failNextPublication = false;
    const root = {
        has(id) { return id === "htmlPanel"; },
        onChange(id, callback) { callbacks.set(id,callback); return this; },
        off(id, kind, callback) {
            if (kind === "change" && callbacks.get(id) === callback) callbacks.delete(id);
        },
        set(id, patch) {
            if (failNextPublication) {
                failNextPublication = false;
                throw new Error("forced UI publication failure");
            }
            changes.push([id,patch]);
            return this;
        }
    };
    const binding = sdk.UI.bindShaderMaterials(root,"htmlPanel",[
        {id:"panel", effect:"glow", strength:.5}
    ]);
    callbacks.get("htmlPanel")({value:JSON.stringify({
        ns_material_layout:1,regions:[["panel",.1,.1,.6,.5]]
    })});
    let regions=JSON.parse(changes.at(-1)[1].ui_shader_materials).regions;
    assert.equal(regions.length,1);
    assert.equal(regions[0].strength,.5);
    failNextPublication = true;
    assert.throws(() => binding.set("panel",{strength:.8}), /forced UI/);
    assert.equal(JSON.parse(changes.at(-1)[1].ui_shader_materials).regions[0].strength,.5);
    // A rejected GPU update must be retryable without a stale cache or state.
    binding.set("panel",{strength:.8});
    regions=JSON.parse(changes.at(-1)[1].ui_shader_materials).regions;
    assert.equal(regions[0].strength,.8);
    assert.equal(binding.count,1);
    binding.dispose();
    assert.equal(callbacks.size,0);
    assert.deepEqual(JSON.parse(changes.at(-1)[1].ui_shader_materials).regions,[]);
}
console.log("PASS SDK lifecycle: native rollback, once, script timers, teardown, UI GPU materials");
