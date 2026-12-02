"use strict";
// Data-driven weapon component modifiers, deterministic shots and damage model.
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const api=path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/weapon");
const read=file=>fs.readFileSync(path.join(api,file),"utf8");
const shots=[],impacts=[];
let providerShot=null,created=0;
const entity={alive:true,root:{index:22},destroy(){this.alive=false;}};
const owner={alive:true,root:{index:9},
    snapshot:{position:{x:0,y:1,z:0}}};
const env={
    Script:class {},
    Player:{index:7,entityId:"7",paused:false,
        config:{},eye:()=>({x:0,y:1.62,z:0})},
    Camera:{mode:()=>"third_person"},
    Input:{mouseDown:()=>false,isDown:()=>false},
    NorthStar:{modules:{engine:{Keys:{R:82}}}},
    Contracts:{vector:()=>{},options:value=>value},
    Factory:{prefab:()=>{created++;return {
        alive:true,root:{index:22},destroy(){this.alive=false;}
    };}},
    Scene:{
        attachToBone:()=>true,detachFromBone:()=>true,
        playAnimation:()=>{},attachmentPoint:(_,p)=>({...p}),
        get:index=>index===6?{id:"6",index,mass:0.0,
             position:{x:0,y:0,z:5}}:null
    },
    Collision:{sweepSphere:(from,to,radius)=>{
        shots.push({from,to,radius});
        return {index:6,fraction:0.5};
    }},
    WeaponEffects:{fire:()=>{},kick:()=>{},resetMotion:()=>{},
        advanceMotion:()=>{}},
    Logger:{info:()=>{},warn:()=>{}},
    Audio:{play:()=>0}
};
vm.runInNewContext([
    read("ballistics.js"),read("damage.js"),
    read("profile_validation.js")+"\n"+read("weapon.js"),read("catalog.js"),
    "globalThis.Ballistics=WeaponBallistics;"+
    "globalThis.Weapon=Weapon;globalThis.WeaponController=WeaponController;"+
    "globalThis.Damage=WeaponDamage;"
].join("\n"),env,{filename:"weapon_stat_pipeline.js"});
const {Ballistics,Weapon,WeaponController,Damage}=env;
Damage.register({id:"6",index:6,health:100,armor:30,absorption:.6});
const base={
    prefab:"prefabs/weapons/test.nprefab",enabled:true,
    grip:{bone:"r_hand_prop_attachment"},
    muzzleLocal:{x:0,y:0,z:0},emitCasing:false,
    magazineSize:12,reserveAmmo:24,roundsPerSecond:5,
    reloadSeconds:1.5,range:100,sweepRadius:0.025,
    fireMode:"semi",damage:40,minimumDamage:10,
    damageFalloffStart:20,damageFalloffEnd:80,
    accuracyDegrees:2,aimAccuracyDegrees:0.5
};
assert.equal(Weapon.register("test",base).damage,40);
Weapon.registerComponent("choke",{
    slot:"barrel",allowedWeapons:["test"],
    modifiers:{damage:10,minimumDamage:5,
        accuracyDegrees:-0.5,aimAccuracyDegrees:-0.2}
});
assert.throws(()=>Weapon.register("bad",{...base,damage:NaN}),
    /invalid damage/);
assert.throws(()=>Weapon.register("bad",{...base,
    damageFalloffStart:85,damageFalloffEnd:80}),/falloff/);
assert.throws(()=>Weapon.register("bad",{...base,
    aimAccuracyDegrees:2.2}),/accuracy/);
assert.throws(()=>Weapon.registerComponent("bad",{
    slot:"barrel",modifiers:{nonsense:1}}),/modifier/);
// Inventory stat composition is covered by engine_weapon_api_smoke;
// this test verifies the real controller and physics ray use these stats.
const effective={...base,enabled:true,damage:50,minimumDamage:15,
    accuracyDegrees:1.5,aimAccuracyDegrees:0.3};
let hitEvent=null;
const gun=new WeaponController({profile:()=>effective,holder:()=>owner,
    playerDriven:false,onHit:event=>{hitEvent=event;impacts.push(event);}});
gun.start();
assert.equal(created,1);
assert.throws(()=>gun.reconfigure({...effective,initialAmmo:12,
    damage:-5}),/Invalid reconfigured weapon stat/);
assert.equal(gun.ammo,12,"Invalid reconfigure preserves live ammunition");
assert.equal(gun.fire(),true);
assert.equal(gun.ammo,11);
assert.equal(impacts.length,1);
assert.equal(hitEvent.damage,32.5);
assert.equal(hitEvent.damageResult.applied,true);
assert.equal(hitEvent.damageResult.armorDamage,19.5);
assert.equal(hitEvent.damageResult.healthDamage,13);
assert.equal(Damage.state("6").health,87);
assert(Math.abs(hitEvent.impact.distance-50)<1e-9);
assert(Math.abs(hitEvent.impact.falloff-0.5)<1e-9);
assert.equal(hitEvent.shot.spreadDegrees,1.5);
assert.equal(hitEvent.shot.shotSerial,1);
const firstRay=shots.at(-1);
assert.equal(firstRay.from.x,0);
assert.equal(firstRay.from.y,0);
assert.equal(firstRay.from.z,0);
assert(Math.hypot(firstRay.to.x,firstRay.to.y)>0);
assert(Math.abs(Math.hypot(
    hitEvent.shot.direction.x,
    hitEvent.shot.direction.y,
    hitEvent.shot.direction.z)-1)<1e-8);
gun.stop();
const exact=Ballistics.solve({
    weaponIndex:22,muzzleLocal:{x:0,y:0,z:0},
    range:100,radius:.01,mode:"barrel",spreadDegrees:0
});
assert.equal(exact.direction.x,0);
assert.equal(exact.direction.y,0);
assert.equal(exact.direction.z,1);
const repeatInput={weaponIndex:22,muzzleLocal:{x:0,y:0,z:0},
    range:100,radius:.01,mode:"barrel",spreadDegrees:1,shotSerial:83};
const shotA=Ballistics.solve(repeatInput);
const shotB=Ballistics.solve(repeatInput);
assert.deepEqual(JSON.parse(JSON.stringify(shotA.direction)),
    JSON.parse(JSON.stringify(shotB.direction)));
const shotC=Ballistics.solve({...repeatInput,shotSerial:84});
assert.notEqual(shotA.direction.x,shotC.direction.x);
const near=Ballistics.impact({shot:{hit:{fraction:.1},
    shotRay:{from:{x:0,y:0,z:0},to:{x:0,y:0,z:100}}},
    damage:40,minimumDamage:10,
    damageFalloffStart:20,damageFalloffEnd:80});
assert.equal(near.damage,40);
const far=Ballistics.impact({shot:{hit:{fraction:1},
    shotRay:{from:{x:0,y:0,z:0},to:{x:0,y:0,z:100}}},
    damage:40,minimumDamage:10,
    damageFalloffStart:20,damageFalloffEnd:80});
assert.equal(far.damage,10);
const endOnly=Ballistics.impact({shot:{hit:{fraction:.4},
    shotRay:{from:{x:0,y:0,z:0},to:{x:0,y:0,z:100}}},
    damage:40,minimumDamage:10,damageFalloffEnd:80});
assert(Math.abs(endOnly.damage-25)<1e-9,
    "An end-only falloff begins at the physical muzzle");
const legacy=Ballistics.impact({shot:{hit:{fraction:.5},
    shotRay:{from:{x:0,y:0,z:0},to:{x:0,y:0,z:100}}},
    damage:40});
assert.equal(legacy.damage,40,
    "Absent damage falloff must preserve legacy damage");
assert.throws(()=>Ballistics.impact({shot:{hit:{fraction:.5},
    shotRay:{from:{x:0,y:0,z:0},to:{x:0,y:0,z:100}}},
    damage:-1}),/Invalid/);
assert.throws(()=>Ballistics.solve({...repeatInput,spreadDegrees:21}),
    /Invalid shared weapon ballistic/);
console.log("PASS weapon stats: components, cone, deterministic shots, falloff, impact events");