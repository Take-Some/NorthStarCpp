"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const calls=[];
const context={engine:{scene:{animation:{
    setAnimationGraph:(id,ref)=>{calls.push(["graph",id,ref]);return true;},
    setAnimationGraphParameter:(id,name,value)=>{calls.push(["axis",id,name,value]);return true;}
}}}};
const source=fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/scene/scene.js"),"utf8");
vm.runInNewContext(source+"\nthis.Scene=Scene;",context);
const Scene=context.Scene;
const graph="characters/tmp/abby/animations/locomotion_2d.nagraph.xml";
assert.equal(Scene.setAnimationGraph(3,graph),true);
assert.equal(Scene.setAnimationGraphParameter(3,"localX",-.8),true);
assert.equal(Scene.setAnimationGraphParameter(3,"localZ",2.2),true);
assert.equal(Scene.setAnimationGraph(3,""),true);
assert.deepEqual(calls,[["graph",3,graph],["axis",3,"localX",-.8],
    ["axis",3,"localZ",2.2],["graph",3,""]]);
assert.throws(()=>Scene.setAnimationGraph(-1,graph),/safe|graph|Expected/i);
assert.throws(()=>Scene.setAnimationGraph(3,"../unsafe.nagraph.xml"),/safe|graph|Expected/i);
assert.throws(()=>Scene.setAnimationGraph(3,"characters/../../x.nagraph.xml"),/safe|graph|Expected/i);
assert.throws(()=>Scene.setAnimationGraphParameter(3,"bad name",2),/Invalid/);
assert.throws(()=>Scene.setAnimationGraphParameter(3,"localX",Infinity),/Invalid/);
console.log("PASS Scene AnimationGraph native API forwards validated graph and X/Z axes");
