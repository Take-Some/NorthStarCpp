"use strict";
// No GTA source code is linked: this exercises the NorthStar-only
// motion-state/reflex policy on frame-rate-independent synthetic Jolt data.
const {strict:assert}=require("node:assert"),fs=require("node:fs"),
    path=require("node:path"),vm=require("node:vm");
const source=fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/character/endorphin.js"),"utf8");
const sandbox={};vm.runInNewContext(source+"\nthis.EndorphinClass=Endorphin;",sandbox);
const Motion=sandbox.EndorphinClass;
function sample(m,velocity={x:0,y:0,z:0},extra={}) {
    return m.sample({x:0,y:0,z:0},1/60,{
        motion:{grounded:true,velocity,...extra}});
}
const motor=new Motion({movementThreshold:.15});
let first=motor.sample({x:0,y:0,z:0},0);
assert.equal(first.phase,"idle");
first=sample(motor,{x:1.8,y:0,z:0});
assert.equal(first.phase,"starting");
assert.equal(first.gait,"walk");
assert.ok(Math.abs(first.direction.x-1)<1e-5);
assert.equal(sample(motor,{x:1.8,y:0,z:0}).phase,"moving");
let stop=sample(motor);
assert.equal(stop.phase,"stopping");
assert.equal(stop.gait,"idle");
assert.equal(sample(motor,{x:0,y:0,z:0},{crouched:true}).state,"crouchIdle");
motor.react({action:"obstacle"});
let obstacle=sample(motor);
assert.equal(obstacle.state,"obstacleBrace");
assert.equal(obstacle.phase,"reacting");
motor.react({action:"recover"});
assert.equal(sample(motor).state,"idle");
motor.react({action:"trip"});
assert.equal(sample(motor).state,"obstacleBrace");
motor.react({action:"recover"});
sample(motor);
let airborne=sample(motor,{x:0,y:3,z:0},{grounded:false,state:"jumping"});
assert.equal(airborne.state,"jumping");
assert.equal(airborne.phase,"takeoff");
airborne=sample(motor,{x:0,y:-5,z:0},{grounded:false,state:"falling"});
assert.equal(airborne.state,"falling");
let landed=sample(motor,{x:0,y:0,z:0},{grounded:true,landed:true,impactSpeed:6,fallDistance:2});
assert.equal(landed.state,"landingMedium");
assert.equal(landed.phase,"reacting");
const abrupt=new Motion({movementThreshold:.15});
abrupt.sample({x:0,y:0,z:0},0);
let turn=sample(abrupt,{x:3,y:0,z:0});
assert.ok(Math.abs(turn.travelHeading-Math.PI/2)<1e-5,
    "Authored directional clip must use actual physics tangent");
turn=sample(abrupt,{x:0,y:0,z:-3});
assert.ok(Math.abs(Math.abs(turn.travelHeading)-Math.PI)<1e-5,
    "Travel heading was smoothed and caused fractional pivot clips");
assert.ok(Math.abs(turn.heading-turn.travelHeading)>.15,
    "Presentation yaw smoothing must remain separate");
console.log("PASS Endorphin: walk/stop/crouch/obstacle/trip/recover/jump/fall/land and movement facing");
