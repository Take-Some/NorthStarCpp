"use strict";
// Checks 8-way, speed-independent pose choices before native V8 integration.
// No gameplay-world translation or character yaw is written by this selector.
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const source=fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/character/locomotion_direction.js"),"utf8");
const context={};
vm.runInNewContext(source+"\nthis.Selector=LocomotionDirectionSelector;",context);
const clips=new Map();
for(const gait of ["walk","run"])for(const mode of [
    "diagonal_left","diagonal_right","strafe_left","strafe_right","backward"
])clips.set(gait+"_"+mode,{name:gait+"_"+mode});
const selector=new context.Selector();
const choose=(deg,gait="run")=>
    selector.select(gait,deg*Math.PI/180,0,null,clips)?.name??"forward";
assert.equal(choose(0),"forward");
assert.equal(choose(40),"run_diagonal_right");
assert.equal(choose(65),"run_diagonal_right"); // stick near 67.5°
assert.equal(choose(85),"run_strafe_right");
assert.equal(choose(63),"run_strafe_right"); // sticky on the way back
assert.equal(choose(40),"run_diagonal_right");
assert.equal(choose(135),"run_strafe_right"); // don't jitter at boundary
assert.equal(choose(170),"run_backward");
selector.reset();
assert.equal(choose(-45),"run_diagonal_left");
assert.equal(choose(-90),"run_strafe_left");
assert.equal(choose(-178),"run_backward");
selector.reset();
assert.equal(choose(-45,"walk"),"walk_diagonal_left");
assert.equal(choose(91,"walk"),"walk_strafe_right");
selector.reset();
assert.equal(choose(48,"sprint"),"run_diagonal_right");
selector.reset();
assert.equal(choose(0),"forward");
assert.equal(choose(25),"forward"); // entry threshold plus hysteresis
assert.equal(choose(41),"run_diagonal_right");
assert.equal(choose(15),"forward");
assert.equal(selector.select("idle",0,0,null,clips),null);
assert.equal(selector.sector,0);
const missing=new Map();
assert.equal(selector.select("run",Math.PI/2,0,null,missing),null);
assert.equal(selector.sector,0);
assert.equal(selector.select("run",NaN,0,null,clips),null);
console.log("PASS 8-way locomotion, 45/90/180, hysteresis, sprint fallback, idle reset");
