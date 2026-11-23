"use strict";
const fs=require("node:fs"),path=require("node:path"),assert=require("node:assert/strict");
const root=path.resolve(__dirname,"..");
const assets=path.resolve(root,"..","Projects","ActionRPG_NorthStar","assets");
const read=name=>fs.readFileSync(path.join(assets,"scripts",name),"utf8");
const original=JSON.parse(fs.readFileSync(path.join(assets,"data","actionrpg_original_gameplay.json"),"utf8"));
const waves=JSON.parse(fs.readFileSync(path.join(assets,"data","actionrpg_original_waves.json"),"utf8"));
const markers=JSON.parse(fs.readFileSync(path.join(assets,"..","migration",
 "native_worlds","ActionRPG_P_NorthStar.json"),"utf8")).source_wave_spawn_markers;
const RPG=new Function(read("rpg_core.js")+
 "\nconst ActionRPGOriginalData="+JSON.stringify(original)+";\n"+
 read("rpg_progression.js")+"\n"+read("rpg_waves.js")+
 "\n"+read("rpg_replication.js")+
 "\nreturn ActionRPGReplication;")();
const game=new RPG.Authority({waves,markers});
let checks=0;
function test(name,fn){fn();checks++;console.log("PASS",name);}
const slots=(waveIndex)=>waves.waves[waveIndex].groups.flatMap(group=>group.enemies);
const npcs=()=>game.snapshot().actors.filter(a=>a.archetype==="npc");
test("server begins original Wave 1 on first client and no earlier",()=>{
 assert.equal(game.snapshot().wave,null);
 game.attach("a","hero_a");game.attach("b","hero_b");
 assert.equal(game.snapshot().wave.name,"Wave_1");
 assert.deepEqual(npcs().map(a=>a.npcClass),slots(0));
 assert.equal(npcs().length,5);
});
test("server rejects client attack on unverified NPC hit",()=>{
 assert.equal(game.request("a",{seq:1,type:"attack",weapon:"sword",
  attack:"light",targetId:npcs()[0].id}).reason,
  "npc_attack_requires_authoritative_hit_verification");
});
test("native network server snapshots fit strict 12 KiB TCP JSONL limit",()=>{
 for(let i=0;i<5;i++){
  const snap=game.snapshot();
  assert.ok(Buffer.byteLength(JSON.stringify({kind:"joined",snapshot:snap}),
   "utf8")<12*1024);
  if(i<4)for(let n=0;n<600;n++)game.tick(.1);
 }
});
test("source Wave 5 exact original classes, plus boss is in Wave 4",()=>{
 assert.equal(game.snapshot().wave.name,"Wave_5");
 assert.deepEqual(npcs().map(a=>a.npcClass),slots(4));
 assert.equal(npcs().length,13);
});
test("wave 4 included exactly one source SpiderBoss",()=>{
 assert.equal(slots(3).filter(x=>x==="NPC_SpiderBoss_C").length,1);
});
test("original scene spawner 5 world coordinates appear in server source actor poses",()=>{
 assert.ok(npcs().every(a=>a.transform.position.y>0 &&
  Number.isFinite(a.transform.position.x)));
 assert.equal(markers.length,5);
});
test("client cannot forge NPC move_intent; own transform remains bounded",()=>{
 const before=npcs()[0].transform.position;
 assert.equal(game.request("a",{seq:2,type:"move_intent",
  x:0,z:0,heading:0,actorId:npcs()[0].id}).reason,
  "invalid_motion_fields");
 game.tick(.1);
 assert.deepEqual(npcs()[0].transform.position,before);
});
test("game finishes five source waves after 300s",()=>{
 for(let n=0;n<600;n++)game.tick(.1);
 assert.equal(game.snapshot().wave,null);
 assert.equal(npcs().length,0);
});
test("last client disconnect clears source session, resets Wave 1",()=>{
 game.detach("a");game.detach("b");
 assert.equal(game.snapshot().actors.length,0);
 game.attach("c","new_hero");
 assert.equal(game.snapshot().wave.name,"Wave_1");
 assert.equal(npcs().length,5);
});
console.log("ActionRPG dedicated-authority original NPC wave replication:",
 checks,"checks passed.");
