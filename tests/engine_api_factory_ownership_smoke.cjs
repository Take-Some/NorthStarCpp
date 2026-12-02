// Registration lifetime and native capability discovery regression coverage.
// Run: node tests/engine_api_factory_ownership_smoke.cjs
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const root = path.resolve(__dirname, "../engine/northstarcpp/resources/sharedAssets/api");

// Load the canonical sources so failures do not depend on stale generated output.
// Other SDK subsystem integrations are exercised by engine_api_factory_smoke.cjs.
const engine = {ecs:{entities:{get:()=>null}}};
const context = vm.createContext({engine});
vm.runInContext(`
    class Script {
        constructor(options={}) { this.options=options; this.installed=false; }
        install() { this.installed=true; return this; }
    }
    class EntityScript extends Script {}
    class ExampleScript extends Script {}
    class ExampleEntityScript extends EntityScript {}
    const Audio = {supportsVoices:()=>false};
`,context);
for(const file of ["core/contracts.js","core/capabilities.js","core/factory.js","character/endorphin.js"]) {
    vm.runInContext(fs.readFileSync(path.join(root,file),"utf8"),context,{filename:file});
}
const {Factory,API,Capabilities,ExampleScript,ExampleEntityScript} =
    vm.runInContext("({Factory,API,Capabilities,ExampleScript,ExampleEntityScript})",context);

// An old registration can never dispose its replacement, even if callback and
// recipe name are identical. Calling a disposer repeatedly remains harmless.
let receivedAPI;
let receivedThis;
function make(descriptor,api) {
    receivedAPI=api;
    receivedThis=this;
    return descriptor;
}
const descriptor={value:42};
const first=Factory.register("project.ownership",make);
assert.equal(Factory.create("project.ownership",descriptor),descriptor);
assert.equal(receivedAPI,API);
assert.equal(receivedThis,undefined,"custom factories keep their original call receiver");
assert.equal(first.dispose(),true);
assert.equal(first.dispose(),false);
const replacement=Factory.register("project.ownership",make);
assert.equal(first.dispose(),false,"stale disposer must not remove a reused callback");
assert.equal(Factory.create("project.ownership",descriptor),descriptor);
assert.equal([...Factory.kinds()].filter(kind=>kind==="project.ownership").length,1);
assert.throws(()=>Factory.register("project.ownership",()=>0),/already registered/);
assert.equal(Factory.create("project.ownership",descriptor),descriptor,
    "a rejected duplicate must not replace the active recipe");
assert.equal(replacement.dispose(),true);
assert.equal(replacement.dispose(),false);
assert.throws(()=>Factory.create("project.ownership"),/Unknown factory recipe/);

// Dynamic dispatch validates its boundary without invoking kind coercion.
let coerced=false;
for(const kind of [undefined,null,0,[],Symbol("script"),{toString(){coerced=true;return "script";}}]) {
    assert.throws(()=>Factory.create(kind,{}),/Factory kind must be a string/);
}
assert.equal(coerced,false);
for(const kind of ["constructor","toString","__proto__","missing"]) {
    assert.throws(()=>Factory.create(kind,{}),/Unknown factory recipe/);
}

// Generic creation shares the same validation and installation as direct calls.
for(const kind of ["script","entityScript"]) {
    for(const invalid of [undefined,null,1,"invalid",[]]) {
        assert.throws(()=>Factory.create(kind,invalid),/request must be an object/);
    }
    assert.throws(()=>Factory.create(kind,{}),/requires .*Script subclass/);
}
const options={name:"example"};
const script=Factory.create("script",{Type:ExampleScript,options});
assert.equal(script instanceof ExampleScript,true);
assert.equal(script.installed,true);
assert.equal(script.options,options);
const defaultScript=Factory.create("script",{Type:ExampleScript});
assert.equal(defaultScript.installed,true);
assert.deepEqual(Object.keys(defaultScript.options),[]);
const entity={alive:true};
const actor=Factory.create("entityScript",{Type:ExampleEntityScript,entity,options});
assert.equal(actor instanceof ExampleEntityScript,true);
assert.equal(actor.installed,true);
assert.equal(actor.options.entity,entity);
assert.equal(actor.options.name,"example");
assert.equal(Object.hasOwn(options,"entity"),false,"factory must not mutate caller options");
assert.throws(()=>Factory.create("entityScript",{
    Type:ExampleEntityScript,entity:{alive:false}
}),/living entity handle/);

// Standalone locomotion algorithms may run without a complete SDK context.
const isolatedEndorphin=vm.runInNewContext(
    fs.readFileSync(path.join(root,"character/endorphin.js"),"utf8")+"\nEndorphin;");
assert.equal(isolatedEndorphin.canProbe(),false,
    "an unavailable capability catalog must not break optional discovery");

// Character support detection shares the capability catalog and never invokes
// the native sweep merely to discover whether it is available.
const Endorphin=vm.runInContext("Endorphin",context);
assert.equal(Capabilities.has("physics.sweepSphere"),false);
assert.equal(Endorphin.canProbe(),false);
engine.physics={queries:{}};
assert.equal(Endorphin.canProbe(),false);
engine.physics.queries.sweepSphere={};
assert.equal(Endorphin.canProbe(),false,"non-callable native members are unavailable");
let sweepCalls=0;
engine.physics.queries.sweepSphere=()=>{sweepCalls++;return null;};
assert.equal(Capabilities.has("physics.sweepSphere"),true);
assert.equal(Endorphin.canProbe(),true);
assert.equal(sweepCalls,0,"capability detection must not perform a physics query");
delete engine.physics.queries.sweepSphere;
assert.equal(Endorphin.canProbe(),false);
delete engine.physics;

// Prototype names are not declared engine capabilities.
assert.equal(Capabilities.has("ecs.get"),true);
assert.equal(Capabilities.require("ecs.get"),true);
for(const name of ["constructor","toString","toLocaleString","valueOf",
    "hasOwnProperty","isPrototypeOf","propertyIsEnumerable",
    "__defineGetter__","__defineSetter__","__proto__"]) {
    assert.equal(Capabilities.has(name),false,name);
    assert.throws(()=>Capabilities.require(name),error=>
        error.name==="EngineCapabilityError" &&
        error.code==="CAPABILITY_UNAVAILABLE" && error.capability===name);
}
vm.runInContext("Object.prototype.accidentalCapability = () => true",context);
assert.equal(Capabilities.has("accidentalCapability"),false,
    "inherited properties must never be invoked as native probes");
vm.runInContext("delete Object.prototype.accidentalCapability",context);
for(const name of [undefined,null,0,{},[]])assert.equal(Capabilities.has(name),false);
assert.equal(Capabilities.has("unknown.capability"),false);
Object.defineProperty(engine.ecs.entities,"has",{
    get(){throw new Error("provider not ready");}
});
assert.equal(Capabilities.has("ecs.has"),false,"probe failures remain nonfatal");
const capabilities=Capabilities.list();
assert.equal(Object.isFrozen(capabilities),true);
assert.equal(capabilities["ecs.get"],true);
assert.equal(capabilities["ecs.has"],false);
assert.equal(Object.hasOwn(capabilities,"constructor"),false);
console.log("Factory ownership and capability discovery: PASS");
