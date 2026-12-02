"use strict";
// Script/context lifetime contract with native events mocked. Full generated
// bundle compatibility is covered by engine_api_lifecycle_smoke.cjs.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const root = path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api");
const source = ["core/contracts.js", "events/events.js", "core/time.js",
    "core/context.js", "core/script.js"]
    .map(name => fs.readFileSync(path.join(root, name), "utf8")).join("\n");

function fixture({failDispose="", failLogger=false, eagerEvent=""}={}) {
    const listeners=new Map(), warnings=[];
    const engine={
        on(name, callback) {
            if (!listeners.has(name)) listeners.set(name,new Set());
            const set=listeners.get(name);
            set.add(callback);
            if (name===eagerEvent) callback();
            return () => {
                set.delete(callback);
                if (!set.size) listeners.delete(name);
                if (name===failDispose) throw new Error("native detach "+name);
            };
        },
        off(name, callback) {
            const set=listeners.get(name);
            set?.delete(callback);
            if (set && !set.size) listeners.delete(name);
        },
        emit(name, value) {
            for (const callback of [...(listeners.get(name)??[])]) callback(value);
        }
    };
    const context=vm.createContext({engine,Logger:{
        warn(message) {
            warnings.push(message);
            if (failLogger) throw new Error("logger failed");
        }
    }});
    vm.runInContext(source+
        "\nglobalThis.sdk={Script,ScriptContext,Time,Events,Scheduler};",context);
    return {sdk:context.sdk,engine,listeners,warnings};
}

const tests=[];
function test(name,body) { tests.push([name,body]); }

test("one resource has one owner cleanup, in reverse registration order",()=>{
    const {sdk:{ScriptContext}}=fixture();
    const context=new ScriptContext(), seen=[];
    const first={dispose(){seen.push("first");}};
    const second=()=>seen.push("second");
    assert.equal(context.own(first),first);
    context.own(second);
    context.own(first);
    context.own(second);
    assert.equal(context.dispose(),true);
    assert.equal(context.dispose(),false);
    assert.deepEqual(seen,["second","first"]);
});

test("throwing cleanup and logger cannot abandon remaining resources",()=>{
    const {sdk:{ScriptContext}}=fixture({failLogger:true});
    const context=new ScriptContext(), seen=[];
    context.after(0,()=>seen.push("timer"));
    context.own(()=>seen.push("last"));
    context.own(()=>{seen.push("failure");throw new Error("cleanup failed");});
    assert.doesNotThrow(()=>context.dispose());
    assert.deepEqual(seen,["failure","last"]);
    assert.equal(context.scheduler.pending,0);
    assert.equal(context.active,false);
});

test("eager listener disposal cannot leak its not-yet-returned token",()=>{
    const {sdk:{ScriptContext,Events},listeners}=fixture({eagerEvent:"ready"});
    const context=new ScriptContext();
    assert.doesNotThrow(()=>context.listen("ready",()=>context.dispose()));
    assert.equal(context.active,false);
    assert.equal(Events.stats().subscribers,0);
    assert.equal(listeners.size,0);
});

test("native unsubscribe failure still releases the whole script lifetime",()=>{
    const {sdk,engine,listeners}=fixture({failDispose:"start"});
    let destroyed=0,owned=0;
    class Example extends sdk.Script { onDestroy(){destroyed++;} }
    const script=new Example().install();
    const context=script.context;
    script.own(()=>owned++);
    script.after(5,()=>{throw new Error("disposed timer ran");});
    engine.emit("update",.25);
    assert.throws(()=>script.uninstall(),/native detach start/);
    assert.equal(destroyed,1);
    assert.equal(owned,1);
    assert.equal(context.active,false);
    assert.equal(context.scheduler.pending,0);
    assert.equal(script.installed,false);
    assert.equal(script.context,null);
    assert.equal(sdk.Time.delta,0);
    assert.equal(sdk.Events.stats().subscribers,0);
    assert.equal(listeners.size,0);
    assert.equal(script.uninstall(),false);
});

test("timer uninstall prevents update in the same frame",()=>{
    const {sdk,engine,listeners}=fixture();
    let updates=0;
    class Example extends sdk.Script { update(){updates++;} }
    const script=new Example().install();
    script.after(0,()=>script.uninstall());
    engine.emit("update",.1);
    assert.equal(updates,0);
    assert.equal(script.installed,false);
    assert.equal(listeners.size,0);
});

test("timer reinstall cannot deliver an old frame to the new lifetime",()=>{
    const {sdk,engine}=fixture();
    let updates=0;
    class Example extends sdk.Script { update(){updates++;} }
    const script=new Example().install();
    const oldContext=script.context;
    script.after(0,()=>{script.uninstall();script.install();});
    engine.emit("update",.1);
    assert.equal(updates,0);
    assert.equal(oldContext.active,false);
    assert.notEqual(script.context,oldContext);
    engine.emit("update",.1);
    assert.equal(updates,1);
    script.uninstall();
});

test("eager start may uninstall without later registrations",()=>{
    const {sdk,listeners}=fixture({eagerEvent:"start"});
    let destroyed=0;
    class Example extends sdk.Script {
        start(){this.uninstall();}
        onDestroy(){destroyed++;}
    }
    const script=new Example();
    assert.equal(script.install(),script);
    assert.equal(script.installed,false);
    assert.equal(destroyed,1);
    assert.equal(listeners.size,0);
});

test("stop reinstall is not removed by the old stop callback",()=>{
    const {sdk,engine}=fixture();
    let stops=0,updates=0;
    class Example extends sdk.Script {
        stop(){stops++;this.uninstall();this.install();}
        update(){updates++;}
    }
    const script=new Example().install();
    engine.emit("stop");
    assert.equal(stops,1);
    assert.equal(script.installed,true);
    engine.emit("update",.2);
    assert.equal(updates,1);
    script.uninstall();
});

test("callback failure plus cleanup failure does not block other scripts",()=>{
    const {sdk,engine,listeners}=fixture({failDispose:"start",failLogger:true});
    let goodUpdates=0;
    class Broken extends sdk.Script { update(){throw new Error("script failed");} }
    class Healthy extends sdk.Script { update(){goodUpdates++;} }
    const broken=new Broken().install(), healthy=new Healthy().install();
    assert.doesNotThrow(()=>engine.emit("update",.1));
    assert.equal(broken.installed,false);
    assert.equal(healthy.installed,true);
    assert.equal(goodUpdates,1);
    assert.throws(()=>healthy.uninstall(),/native detach start/);
    assert.equal(listeners.size,0);
});

test("long native frame does not uninstall a healthy script",()=>{
    const {sdk,engine}=fixture();
    let updates=0,timers=0;
    class Example extends sdk.Script { update(dt){updates++;assert.equal(dt,2);} }
    const script=new Example().install();
    script.every(.01,()=>timers++);
    engine.emit("update",2);
    assert.equal(script.installed,true);
    assert.equal(updates,1);
    assert.equal(timers,8);
    script.uninstall();
});

test("old script stop releases cannot detach a replacement script's clock",()=>{
    const {sdk,engine}=fixture();
    let updates=0;
    class Restarting extends sdk.Script {
        stop(){this.uninstall();this.install();}
        update(){updates++;}
    }
    const restarted=new Restarting().install();
    const oldPeer=new sdk.Script().install();
    engine.emit("stop");
    assert.equal(restarted.installed,true);
    assert.equal(oldPeer.installed,false);
    engine.emit("update",.25);
    assert.equal(updates,1);
    assert.equal(sdk.Time.delta,.25);
    assert.equal(sdk.Time.frame,1);
    restarted.uninstall();
    assert.equal(sdk.Events.stats().subscribers,0);
});

test("disposing a context retires its script on the next event",()=>{
    const {sdk,engine,listeners}=fixture();
    const script=new sdk.Script().install();
    script.context.dispose();
    engine.emit("stop");
    assert.equal(script.installed,false);
    assert.equal(listeners.size,0);
    assert.equal(sdk.Time.delta,0);
});

test("eager start context disposal retires the incomplete installation",()=>{
    const {sdk,listeners}=fixture({eagerEvent:"start"});
    class Example extends sdk.Script { start(){this.context.dispose();} }
    const script=new Example().install();
    assert.equal(script.installed,false);
    assert.equal(listeners.size,0);
});

test("an old callback error cannot uninstall its replacement context",()=>{
    const {sdk,engine}=fixture();
    let updates=0;
    class Example extends sdk.Script {
        update(){
            updates++;
            if(updates===1){this.uninstall();this.install();throw new Error("old lifetime");}
        }
    }
    const script=new Example().install();
    engine.emit("update",.1);
    assert.equal(script.installed,true);
    engine.emit("update",.1);
    assert.equal(updates,2);
    script.uninstall();
});

test("a script-owned event failure cannot block another script",()=>{
    const {sdk,engine,listeners}=fixture();
    const broken=new sdk.Script().install(), healthy=new sdk.Script().install();
    let delivered=0;
    broken.listen("custom.event",()=>{throw new Error("listener failed");});
    healthy.listen("custom.event",()=>delivered++);
    assert.throws(()=>healthy.listen("invalid",null),/callable/);
    assert.doesNotThrow(()=>engine.emit("custom.event"));
    assert.equal(broken.installed,false);
    assert.equal(healthy.installed,true);
    assert.equal(delivered,1);
    healthy.uninstall();
    assert.equal(listeners.size,0);
});

let failed=0;
for (const [name,body] of tests) {
    try { body(); console.log("PASS "+name); }
    catch(error) { failed++; console.error("FAIL "+name+"\n"+error.stack); }
}
if (failed) process.exitCode=1;
console.log(tests.length-failed+"/"+tests.length+" script lifetime checks passed");
