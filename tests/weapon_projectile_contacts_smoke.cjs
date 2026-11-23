"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const src=n=>fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/weapon",n),"utf8");
const objects=new Map([
    [5,{index:5,id:"5",position:{x:0,y:1,z:-1},mass:1}],
    [12,{index:12,id:"12",position:{x:3,y:1,z:0},mass:9}]
]);
const blasts=[],vfx=[],gone=[];
let onContact=null,onStop=null;
let next=100;
const env={
    Scene:{get:i=>objects.get(i)??null,
        attachmentPoint:(_index,v)=>({...v})},
    Collision:{raycast:()=>null},
    Physics:{onContacts:cb=>{onContact=cb;return ()=>onContact=null;},
        applyImpulse:()=>{}},
    Events:{on:(name,fn)=>{assert.equal(name,"stop");onStop=fn;
        return ()=>onStop=null;}},
    VFX:{explosions:{emit:data=>{vfx.push(data);return true;}}},
    Logger:{warn:()=>{}}
};
vm.runInNewContext([
    src("damage.js"),src("explosions.js"),
    src("projectile_contacts.js"),src("projectiles.js"),
    "globalThis.D=WeaponDamage;globalThis.P=WeaponProjectiles;"+
    "globalThis.C=WeaponProjectileContacts;"
].join("\n"),env);
const {D,P,C}=env;
D.register({id:"12",index:12,health:100,armor:25});
P.register("frag",{kind:"explosive",speed:30,lifetime:2,
    radius:.15,blastRadius:5,blastImpulse:12,damage:80,minimumDamage:10});
const request={type:"frag",weaponIndex:25,
    muzzleLocal:{x:0,y:1,z:0},ownerIndex:5};
let spawned=0;
const broken=P.provide({spawn:()=>{spawned++;return {entityIndex:999};}});
assert.throws(()=>P.launch(request),/collision and despawn/);
assert.equal(spawned,0,"Missing native collision/despawn cannot spawn actor");
assert.equal(broken.dispose(),true);
const native=P.provide({
    spawn:()=>{const index=next++;objects.set(index,{
        index,id:String(index+1000),mass:.8,
        position:{x:0,y:1,z:0}});
        return {entityIndex:index};},
    despawn:index=>{gone.push(index);objects.delete(index);return true;}
});
assert.equal(P.available("frag"),true);
const shot=P.launch(request);
assert.equal(shot.projectile.entityIndex,100);
assert.equal(C.activeCount,1);
assert.equal(typeof onContact,"function");
onContact([{first:100,second:-1,phase:0,response:2}],.016);
assert.equal(C.activeCount,0);
assert.deepEqual(gone,[100]);
assert.equal(D.state("12").health<100,true);
assert.equal(vfx.length,1);
assert.equal(onContact,null,"Dispatcher releases after last projectile");
const health=D.state("12").health;
assert.equal(health>0,true);
const second=P.launch(request);
assert.equal(second.projectile.entityIndex,101);
onContact([{first:101,second:12,phase:0,response:2}],.016);
assert.equal(gone.length,2);
assert.equal(vfx.length,2);
assert.equal(C.activeCount,0);
const stale=P.launch(request);
const index=stale.projectile.entityIndex;
objects.set(index,{index,id:"replacement",mass:1,
    position:{x:0,y:1,z:0}});
onContact([{first:index,second:12,phase:0,response:2}],.016);
assert.equal(C.activeCount,0);
assert.equal(gone.includes(index),false,
    "Recycled index must not destroy replacement actor");
assert.equal(vfx.length,2,"Recycled index cannot detonate");
const timed=P.launch(request);
assert.equal(C.activeCount,1);
onContact([],.9);
assert.equal(C.activeCount,1);
onContact([],1.2);
assert.equal(C.activeCount,0);
assert.equal(gone.includes(timed.projectile.entityIndex),true);
assert.equal(vfx.length,2,"Lifetime expiry cannot fake collision explosion");
const live=P.launch(request);
assert.equal(C.activeCount,1);
assert.equal(native.dispose(),true);
assert.equal(C.activeCount,0);
assert.equal(gone.includes(live.projectile.entityIndex),true);
assert.equal(onContact,null);
assert.equal(onStop,null);
D.clear();
console.log("PASS native projectile: Jolt contact, blast, LOS, single detonation, expiry, despawn, stable IDs");
