"use strict";
// No game project or Qt loop: ensure generic root-SDK shot effects are atomic
// at the muzzle and survive a failed physical casing provider.
const fs=require("node:fs"),vm=require("node:vm");
const assert=require("node:assert/strict"),path=require("node:path");
const source=fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js"),"utf8");
const events=[];
const ctx={engine:{
    weaponfx:{effects:{emitShot:(...args)=>{events.push(["flash",...args]);return true;}}},
    physics:{bodies:{setBodyMaterial:()=>true,applyImpulse:(index,x,y,z)=>{
        events.push(["impulse",index,x,y,z]);}}},
    camera:{effects:{recoil:(pitch,yaw,duration)=>{
        events.push(["pitchKick",pitch,yaw,duration]);},
        shake:(amplitude,duration)=>{
        events.push(["recoil",amplitude,duration]);}}},
    logger:{warn:(message)=>{events.push(["warn",message]);}}
}};
vm.runInNewContext(source,ctx);
let throwOnSpawn=false;
ctx.NorthStar.sceneTypes.registerPrefab(class Prefab {
    static instantiate(uri,options) {
        events.push(["spawn",uri,options.position]);
        if(throwOnSpawn)throw Error("synthetic physics spawn failure");
        return {root:{index:12}};
    }
});
const effects=ctx.NorthStar.modules.engine.WeaponEffects;
// PhysicsSurface ABI IDs: 0 unknown; 1 dirt; 2 grass; 3 metal;
// 4 mud; 5 snow; 6 stone; 7 water; 8 wood.
assert.deepStrictEqual(
    [0,1,2,3,4,5,6,7,8].map(materialId=>
        effects.surfaceFromHit({materialId})),
    ["unknown","soil","soil","metal","soil","soil",
     "concrete",null,"wood"]);
assert.equal(effects.surfaceFromHit({materialId:4294967295}),
    "unknown");
assert.equal(effects.surfaceFromHit({materialId:3,surface:"glass"}),
    "glass","Explicit hit surface should override physics category");
const shot={
    muzzle:{x:0,y:1.6,z:.238},
    barrelDirection:{x:0,y:0,z:1},
    casing:{
        origin:{x:.025,y:1.65,z:.07},
        right:{x:1,y:0,z:0},
        up:{x:0,y:1,z:0}
    }
};
const result=effects.fire({
    shot,casingType:"pistol",shellImpulse:1,
    recoil:{amplitude:.024,duration:.13}
});
assert(result.particles);
assert(result.casing && result.casing.root.index===12);
assert.deepStrictEqual(events.map(event=>event[0]),
    ["flash","recoil","pitchKick","spawn","impulse"]);
assert.deepStrictEqual(events[0].slice(1),[0,1.6,.238,0,0,1]);
assert.deepStrictEqual(
    JSON.parse(JSON.stringify(events[3][2])),shot.casing.origin);
assert(effects.stats().casingFailures===0);
events.length=0;
throwOnSpawn=true;
const failed=effects.fire({
    shot,casingType:"pistol",shellImpulse:1,
    recoil:{amplitude:.024,duration:.13}
});
assert.strictEqual(failed.casing,null);
assert(failed.casingFailed);
assert.deepStrictEqual(events.map(event=>event[0]),
    ["flash","recoil","pitchKick","spawn","warn"]);
assert(effects.stats().casingFailures===1);
// Test authoritative ballistic ray reactions, independent of casing physics.
ctx.engine.weaponfx.effects.emitTracer=(...args)=>{
    events.push(["tracer",...args]);return true;
};
ctx.engine.weaponfx.effects.emitImpact=(...args)=>{
    events.push(["impact",...args]);return true;
};
events.length=0;
throwOnSpawn=false;
const resolved={
    ...shot,
    shotRay:{from:shot.muzzle,to:{x:0,y:1.6,z:10.238}},
    direction:{x:0,y:0,z:1},
    hit:{index:9,fraction:.5,normal:{x:0,y:0,z:-1},surface:"metal"},
    blocked:false
};
effects.fire({shot:resolved,emitCasing:false,recoil:null});
assert.deepStrictEqual(events.map(e=>e[0]),["flash","tracer","impact"]);
assert(Math.abs(events[1][6]-5.238)<1e-9);
assert(Math.abs(events[2][3]-5.238)<1e-9);
assert.deepStrictEqual(events[2].slice(4),[0,0,-1,0,0,1,"metal"]);
events.length=0;
effects.fire({shot:{...resolved,hit:null,blocked:false},
              emitCasing:false,recoil:null});
assert.deepStrictEqual(events.map(e=>e[0]),["flash","tracer"]);
// Physical water (ABI material 7) must not get a dusty, permanent wall mark.
events.length=0;
effects.fire({shot:{...resolved,hit:{
    index:9,fraction:.5,materialId:7,normal:{x:0,y:1,z:0}}},
    emitCasing:false,recoil:null});
assert.deepStrictEqual(events.map(e=>e[0]),["flash","tracer"]);
events.length=0;
effects.fire({shot:{...resolved,blocked:true},
              emitCasing:false,recoil:null});
assert.deepStrictEqual(events.map(e=>e[0]),["flash"]);
// Suppression is an actual native VFX policy, not removal of the projectile:
// retain tracer and physical impact while omitting the ordinary muzzle flash.
events.length=0;
effects.fire({shot:resolved,emitCasing:false,recoil:null,emitMuzzleFlash:false});
assert.deepStrictEqual(events.map(e=>e[0]),["tracer","impact"]);
console.log("PASS shared weapon FX: muzzle/recoil/casing, suppressor and authoritative tracer/impact");
