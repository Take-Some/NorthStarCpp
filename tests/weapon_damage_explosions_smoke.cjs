"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const api=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/weapon");
const scene=new Map([
    [1,{id:"101",index:1,mass:0,position:{x:0,y:0,z:0}}],
    [2,{id:"202",index:2,mass:12,position:{x:2,y:0,z:0}}],
    [3,{id:"303",index:3,mass:15,position:{x:4,y:0,z:0}}],
    [4,{id:"404",index:4,mass:1,position:{x:20,y:0,z:0}}],
    [5,{id:"505",index:5,mass:12,position:{x:1,y:0,z:0}}]
]);
const impulses=[],deaths=[],damages=[],vfx=[];
let blocked=true;
const context={
    Scene:{get:index=>scene.get(index)??null},
    Collision:{raycast:(_from,to)=>blocked && to.x===4?{index:99,fraction:.4}:null},
    Physics:{applyImpulse:(index,vector)=>impulses.push({index,vector})},
    VFX:{explosions:{emit:args=>{vfx.push(args);return true;}}},
    Logger:{warn:()=>{}}
};
vm.runInNewContext(
    fs.readFileSync(path.join(api,"damage.js"),"utf-8")+
    fs.readFileSync(path.join(api,"explosions.js"),"utf-8")+
    "globalThis.WeaponDamage=WeaponDamage;"+
    "globalThis.WeaponExplosions=WeaponExplosions;",
    context);
const {WeaponDamage:D,WeaponExplosions:X}=context;
D.register({id:"101",index:1,health:100,team:"red"});
D.register({id:"202",index:2,health:100,armor:30,absorption:.6,
    onDamage:e=>damages.push(e),onDeath:e=>deaths.push(e)});
D.register({id:"303",index:3,health:60,armor:0});
D.register({id:"404",index:4,health:20});
D.register({id:"505",index:5,health:100,team:"red"});
assert.throws(()=>D.register({id:"202",index:2}),/already/);
assert.throws(()=>D.register({id:"999",index:2}),/stable/);
const direct=D.apply({targetIndex:2,damage:20,sourceId:"101",shotId:"101:1"});
assert.equal(direct.applied,true);
assert.equal(direct.armorDamage,12);
assert.equal(direct.healthDamage,8);
assert.equal(D.state("202").armor,18);
assert.equal(D.state("202").health,92);
assert.equal(D.apply({targetIndex:2,damage:20,shotId:"101:1"}).reason,"duplicate");
assert.equal(damages.length,1);
const friendly=D.apply({targetIndex:5,damage:80,sourceId:"101",shotId:"101:2"});
assert.equal(friendly.reason,"friendly");
assert.equal(D.state("505").health,100);
assert.equal(D.apply({targetIndex:2,damage:100,bypassArmor:1,
    sourceId:"101",shotId:"101:3"}).killed,true);
assert.equal(D.state("202").health,0);
assert.equal(deaths.length,1);
assert.equal(D.apply({targetIndex:2,damage:1,shotId:"101:4"}).reason,"dead");
D.restore({id:"202",health:100,armor:30});
assert.equal(D.state("202").dead,false);
const explosion=X.detonate({position:{x:0,y:0,z:0},radius:8,
    damage:80,minimumDamage:0,sourceId:"101",shotId:"blast:1",impulse:12});
assert.equal(explosion.hits.some(h=>h.id==="202"),true);
assert.equal(explosion.hits.some(h=>h.id==="303"),false,
    "Walls block explosive LOS");
assert.equal(explosion.hits.some(h=>h.id==="404"),false,
    "Out of range target is not damaged");
assert.equal(explosion.hits.some(h=>h.id==="505"),false,
    "Friendly actors are protected");
assert.equal(vfx.length,1);
assert.equal(impulses.length,1);
assert.equal(impulses[0].index,2);
assert.equal(X.detonate({position:{x:0,y:0,z:0},radius:8,
    damage:80,sourceId:"101",shotId:"blast:1",emitVfx:false}).hits.length,0,
    "Network replay does not apply blast damage twice");
blocked=false;
const open=X.detonate({position:{x:0,y:0,z:0},radius:8,
    damage:40,minimumDamage:4,sourceId:"101",shotId:"blast:2",emitVfx:false});
assert.equal(open.hits.some(h=>h.id==="303"),true);
assert.equal(open.hits.find(h=>h.id==="303").damage,22);
assert.throws(()=>X.detonate({position:{x:0,y:0,z:0},
    radius:0,damage:12}),/Invalid/);
scene.set(2,{id:"999",index:2,mass:1,position:{x:2,y:0,z:0}});
assert.equal(D.state("202"),null);
assert.equal(D.apply({targetIndex:2,damage:20}),null,
    "Recycled scene indices must never inherit a prior actor's health");
assert.equal(D.unregister("202"),true);
D.clear();
assert.equal(D.targets().length,0);
console.log("PASS WeaponDamage/Explosions: armor, death, stale IDs, LOS, falloff, replay, impulse");
