"use strict";
const fs=require("node:fs"),path=require("node:path"),assert=require("node:assert/strict");
const P=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar");
const A=path.join(P,"assets"),read=x=>fs.readFileSync(path.join(A,"scripts",x),"utf8");
const data=x=>JSON.parse(fs.readFileSync(path.join(A,"data",x),"utf8"));
const source=data("actionrpg_original_gameplay.json");
const waves=data("actionrpg_original_waves.json");
const behavior=data("actionrpg_original_behavior_trees.json");
const montages=data("actionrpg_original_montages.json");
const load=new Function(read("rpg_core.js")+
 "\nconst ActionRPGOriginalData="+JSON.stringify(source)+";\n"+
 read("rpg_progression.js")+"\n"+read("rpg_waves.js")+"\n"+
 read("rpg_montage_timeline.js")+"\n"+read("rpg_ai_blackboard.js")+
 "\n"+read("rpg_server_abilities.js")+"\n"+read("rpg_replication.js")+
 "\nreturn ActionRPGReplication;")();
let n=0;function test(label,fn){fn();n++;console.log("PASS",label);}
const markers=Array.from({length:5},()=>({native_spawn:[0,7,2]}));
function create(blocked=false){
 const geo={rayBlocked:()=>({blocked}),landscapeHeight:()=>7};
 const g=new load.Authority({waves,markers,combat:montages,behavior,
  strictCombat:true,geometry:geo,npcAI:true,
  spawn:{x:-1.3,y:7.1,z:1.5}});
 g.attach("alice","hero");
 return g;
}
const hero=g=>g.snapshot().actors.find(x=>x.id==="hero");
const npcs=g=>g.snapshot().actors.filter(x=>x.archetype==="npc");
test("source BB_Base-backed NPC combat: no damage before original 0.15453 notify",()=>{
 const g=create();
 g.tick(.1);
 assert.equal(hero(g).attributes.health,1000);
 assert.ok(npcs(g).some(x=>x.transform.montage?.name==="AM_Guardian_Attack"));
});
test("NPC attacker server owns original Guardian montage and applies real DamageExecution",()=>{
 const g=create();
 g.tick(.1);g.tick(.1);
 assert.ok(hero(g).attributes.health<1000);
 const event=g.snapshot().combatEvents.at(-1);
 assert.equal(event.sourceNotify,"WeaponAttackNS");
 assert.equal(event.montage,"AM_Guardian_Attack");
 assert.equal(event.serverPositionRangeValidated,true);
});
test("source static obstacle ray denies NPC pursuit and melee damage",()=>{
 const g=create(true);
 for(let j=0;j<14;j++)g.tick(.1);
 assert.equal(hero(g).attributes.health,1000);
 assert.equal(g.snapshot().combatEvents.length,0);
});
test("source Blackboard AI refuses to chase from outside 35 metre preview radius",()=>{
 const geo={rayBlocked:()=>({blocked:false}),landscapeHeight:()=>7};
 const g=new load.Authority({waves,markers,combat:montages,behavior,
  strictCombat:true,geometry:geo,npcAI:true,
  spawn:{x:800,y:7,z:800}});
 g.attach("far","hero");
 const before=npcs(g).map(x=>({...x.transform.position}));
 for(let j=0;j<12;j++)g.tick(.1);
 assert.deepEqual(npcs(g).map(x=>({...x.transform.position})),before);
 assert.equal(hero(g).attributes.health,1000);
});
test("server source NPCs are removed at original 60-second wave transition",()=>{
 const g=create(true);
 for(let i=0;i<600;i++)g.tick(.1);
 assert.equal(g.snapshot().wave.name,"Wave_2");
 assert.equal(npcs(g).length,7);
 assert.ok(npcs(g).every(x=>x.npcClass===waves.waves[1].groups
  .flatMap(group=>group.enemies).find(n=>n===x.npcClass)));
});
console.log("NorthStar source Blackboard/server NPC montage combat:",n,"checks passed.");
