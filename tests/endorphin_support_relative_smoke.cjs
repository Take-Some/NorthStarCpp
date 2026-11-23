"use strict";
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const assert=require("node:assert/strict");
const src=fs.readFileSync(path.join(__dirname,
  "../engine/northstarcpp/resources/sharedAssets/api/character/endorphin.js"),"utf8");
const ctx={};vm.runInNewContext(src+"\nthis.Endorphin=Endorphin;",ctx);
const locomotion=new ctx.Endorphin({movementThreshold:.2});
locomotion.sample({x:0,y:0,z:0},0);
const carrier=locomotion.sample({x:5/60,y:0,z:0},1/60,{motion:{
  state:"idle",grounded:true,velocity:{x:5,y:0,z:0},
  supportVelocity:{x:5,z:0},relativeVelocity:{x:0,y:0,z:0}}});
assert.equal(carrier.gait,"idle","Passive platform transport played running gait");
assert.equal(carrier.speed,0,"Passive platform transport had nonzero gait speed");
const walking=locomotion.sample({x:11/60,y:0,z:0},1/60,{motion:{
  state:"moving",grounded:true,velocity:{x:6,y:0,z:0},
  supportVelocity:{x:5,z:0},relativeVelocity:{x:1,y:0,z:0}}});
assert.equal(walking.gait,"walk");
assert.ok(Math.abs(walking.speed-1)<1e-6);
const flight=locomotion.sample({x:16/60,y:.1,z:0},1/60,{motion:{
  state:"jumping",grounded:false,velocity:{x:5,y:6,z:0},
  relativeVelocity:{x:0,y:6,z:0}}});
assert.ok(Math.abs(flight.speed-5)<1e-6,"Airborne momentum must be world-relative");
console.log("PASS support-relative grounded gait, on-platform locomotion, world-relative airborne momentum");
