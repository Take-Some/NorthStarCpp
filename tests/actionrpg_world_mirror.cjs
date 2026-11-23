"use strict";
const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const ROOT=path.resolve(__dirname,"..");
const P=path.resolve(ROOT,"..","Projects","ActionRPG_NorthStar");
const SOURCE=JSON.parse(fs.readFileSync(path.join(P,"assets/data/actionrpg_original_waves.json"),"utf8"));
const scene=JSON.parse(fs.readFileSync(path.join(P,"migration/native_worlds/ActionRPG_P_NorthStar.json"),"utf8"));
const roster=JSON.parse(fs.readFileSync(path.join(P,"migration/original_enemy_class_roster.json"),"utf8"));
const models=Object.fromEntries(roster.enemies.map(e=>[e.unreal_blueprint_class,e.native_original_ydd]));
const PLAYER_MODEL="characters/unreal/models/Characters__Barbarous__SK_CharM_Barbarous.ydd";
const CLIP="animations/unreal/Characters/Animations/Anim_Sword_Idle.ycd@Anim_Sword_Idle";
const fakeScene=(()=>{
 let id=0;const live=new Map();const operations=[];
 return {live,operations,
  spawn(options){const uid=String(++id);
    const entity={id:uid,index:id,...options};
    live.set(uid,entity);operations.push({type:"spawn",asset:options.asset});
    return entity;},
  moveRuntime(uid,position){assert.ok(live.has(uid));live.get(uid).position=position;},
  rotateRuntime(uid,rotation){assert.ok(live.has(uid));live.get(uid).rotation=rotation;},
  playAnimation(index,ref){assert.ok(typeof ref==="string"&&ref.includes(".ycd@"));
    operations.push({type:"animation",index,ref});},
  destroyRuntime(uid){assert.ok(live.has(uid));live.delete(uid);
    operations.push({type:"destroy",id:uid});}
 };
})();
const memory={};
for(const f of ["rpg_network_world.js"])
 Object.assign(memory,{[f]:fs.readFileSync(path.join(P,"assets/scripts",f),"utf8")});
const context=vm.createContext({});
vm.runInContext(memory["rpg_network_world.js"]+
 ";this.Mirror=ActionRPGWorldClient.Mirror",context);
const m=new context.Mirror(fakeScene,PLAYER_MODEL,
 {idle:CLIP,walk:CLIP,run:CLIP},()=>{},models,
 {goblin:{idle:CLIP},avalanche:{idle:CLIP},spider:{idle:CLIP}});
const SOURCE_MARKERS=scene.source_wave_spawn_markers;
function snapshot(wave,remote=true){
 const enemies=wave.groups.flatMap((g,gi)=>g.enemies.map((cls,order)=>({
  id:"npc-w"+wave.name+"-g"+gi+"-e"+order,archetype:"npc",npcClass:cls,
  transform:{position:{x:SOURCE_MARKERS[gi%5].native_spawn[0],
    y:7,z:SOURCE_MARKERS[gi%5].native_spawn[2]},
    heading:0,animation:"idle"}})));
 if(remote)enemies.unshift({id:"other_player",archetype:"player",
  transform:{position:{x:1,y:7,z:1},heading:0,animation:"run"}});
 return {revision:++snapshot.rev,actors:enemies};
}
snapshot.rev=0;
let checks=0;
function test(name,fn){fn();checks++;console.log("PASS",name);}
test("source Wave1 replicated 5 original Gruntling L01 YDDs",()=>{
 m.sync(snapshot(SOURCE.waves[0]),"local");
 const assets=[...fakeScene.live.values()].map(e=>e.asset);
 assert.equal(assets.length,6);
 assert.equal(assets.filter(x=>x===PLAYER_MODEL).length,1);
 assert.equal(assets.filter(x=>x===models.NPC_Goblin_Level_01_C).length,5);
});
test("source Wave2 removes Wave1 and uses correct original source classes",()=>{
 m.sync(snapshot(SOURCE.waves[1]),"local");
 assert.equal(fakeScene.live.size,8);
 const loaded=[...fakeScene.live.values()].map(e=>e.asset);
 for(const className of SOURCE.waves[1].groups.flatMap(g=>g.enemies))
  assert.ok(loaded.includes(models[className]));
});
test("Wave3 all 14 original enemies respect source class YDD and despawn prior",()=>{
 m.sync(snapshot(SOURCE.waves[2]),"local");
 assert.equal(fakeScene.live.size,15);
 const expected=SOURCE.waves[2].groups.flatMap(g=>g.enemies)
   .map(x=>models[x]).sort();
 const actual=[...fakeScene.live.values()].map(x=>x.asset)
   .filter(x=>x!==PLAYER_MODEL).sort();
 assert.deepEqual(actual,expected);
});
test("source Spider Boss Wave4 is loaded as original Greater Spider YDD",()=>{
 m.sync(snapshot(SOURCE.waves[3]),"local");
 assert.equal(fakeScene.live.size,11);
 const boss=fakeScene.operations.filter(x=>x.type==="spawn"&&x.asset===models.NPC_SpiderBoss_C);
 assert.equal(boss.length,1);
});
test("Wave5 source classes exact, stale NPC actors destroyed",()=>{
 m.sync(snapshot(SOURCE.waves[4]),"local");
 assert.equal(fakeScene.live.size,14);
 assert.deepEqual([...fakeScene.live.values()].filter(x=>x.asset!==PLAYER_MODEL)
  .map(x=>x.asset).sort(),SOURCE.waves[4].groups.flatMap(g=>g.enemies)
   .map(x=>models[x]).sort());
});
test("end of session destroys all remaining server-owned render proxy entities",()=>{
 m.sync({revision:++snapshot.rev,actors:[]},"local");
 assert.equal(fakeScene.live.size,0);
});
test("invalid unknown source NPC class cannot instantiate invented asset",()=>{
 assert.throws(()=>m.sync({revision:++snapshot.rev,actors:[{
  id:"intruder",archetype:"npc",npcClass:"UNKNOWN",
  transform:{position:{x:0,y:0,z:0},heading:0,animation:"idle"}}]},"local"),
  {name:"Error"});
});
console.log("NorthStar source-class cross-wave NPC remote visual mirror:",
 checks,"checks passed.");
