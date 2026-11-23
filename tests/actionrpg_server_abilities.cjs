"use strict";
const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path");
const root=path.resolve(__dirname,"..");
const base=path.resolve(root,"..","Projects","ActionRPG_NorthStar","assets");
const read=name=>fs.readFileSync(path.join(base,"scripts",name),"utf8");
const load=name=>JSON.parse(fs.readFileSync(path.join(base,"data",name),"utf8"));
const catalog=load("actionrpg_original_gameplay.json");
const montages=load("actionrpg_original_montages.json");
const waves=load("actionrpg_original_waves.json");
const source=new Function(read("rpg_core.js")+
 "\nconst ActionRPGOriginalData="+JSON.stringify(catalog)+";\n"+
 read("rpg_progression.js")+"\n"+read("rpg_waves.js")+"\n"+
 read("rpg_montage_timeline.js")+"\n"+read("rpg_server_abilities.js")+
 "\n"+read("rpg_replication.js")+"\nreturn {Authority:ActionRPGReplication.Authority,Ability:ActionRPGServerAbilities.Runtime,Attributes:ActionRPG.Attributes,Progression:ActionRPGProgression};")();
const {Authority}=source;
let tests=0;function check(title,fn){fn();tests++;console.log("PASS",title);}
const marker={native_spawn:[0,7,2]};
const near={native_spawn:[0,7,2]};
const markers=[marker,near,near,near,near];
function session(spawn={x:-1.3,y:7,z:-.1}){
 const server=new Authority({spawn,waves,markers,combat:montages,strictCombat:true});
 server.attach("alice","player_one");
 return server;
}
check("dedicated strict authority bans old target-directed instant attacks",()=>{
 const a=session();
 const target=a.snapshot().actors.find(x=>x.npcClass)?.id;
 const outcome=a.request("alice",{seq:1,type:"attack",weapon:"sword",
  attack:"light",targetId:target});
 assert.equal(outcome.reason,"legacy_attack_requires_server_montage_hit");
});
check("Unreal original sword montage is started; server health unchanged before hit notify",()=>{
 const a=session();
 const target=a.snapshot().actors.find(x=>x.npcClass);
 const started=a.request("alice",{seq:1,type:"ability_begin",action:"sword_light"});
 assert.equal(started.ok,true);
 assert.equal(started.montage,"AM_Attack_Sword");
 assert.equal(a.snapshot().actors.find(x=>x.id==="player_one").transform.montage.name,
   "AM_Attack_Sword");
 a.tick(.035);
 assert.equal(a.snapshot().actors.find(x=>x.id===target.id).attributes.health,300);
});
check("real WeaponAttackNS t=0.05628 activates source SwordDamage; server chooses target",()=>{
 const a=session();
 const target=a.snapshot().actors.find(x=>x.npcClass);
 a.request("alice",{seq:1,type:"ability_begin",action:"sword_light"});
 a.tick(.035);a.tick(.035);
 const hit=a.snapshot().actors.find(x=>x.id===target.id);
 assert.equal(hit.attributes.health,200);
 const event=a.snapshot().combatEvents.at(-1);
 assert.equal(event.type,"hit");assert.equal(event.target,target.id);
 assert.equal(event.sourceNotify,"WeaponAttackNS");
 assert.equal(event.damage,100);
 assert.equal(event.serverPositionRangeValidated,true);
 assert.equal(event.serverJoltCollisionValidated,false);
});
check("cannot restart attack before original first montage clip completes",()=>{
 const a=session();
 assert.equal(a.request("alice",{seq:1,type:"ability_begin",action:"sword_light"}).ok,true);
 assert.equal(a.request("alice",{seq:2,type:"ability_begin",action:"sword_light"}).reason,
    "montage_already_active");
});
check("server rejects arbitrary target/damage fields in ability activation",()=>{
 const a=session();
 assert.equal(a.request("alice",{seq:1,type:"ability_begin",action:"sword_light",
    targetId:"npc-w1-g1-e1",damage:999999}).reason,"invalid_ability_fields");
 assert.equal(a.snapshot().combatEvents.length,0);
});
check("server rejects fake ability that has no original Unreal AnimMontage",()=>{
 const a=session();
 assert.equal(a.request("alice",{seq:1,type:"ability_begin",action:"super_admin_kill"}).reason,
 "unverified_source_ability");
});
check("out-of-range player can't damage server NPC even after source notify",()=>{
 const a=session({x:-1.3,y:7,z:-32});
 const initial=a.snapshot().actors.find(x=>x.npcClass);
 a.request("alice",{seq:1,type:"ability_begin",action:"sword_light"});
 a.tick(.1);
 assert.equal(a.snapshot().actors.find(x=>x.id===initial.id).attributes.health,300);
 assert.equal(a.snapshot().combatEvents.length,0);
});
check("server facing cone excludes source enemies behind actor",()=>{
 const a=session({x:-1.3,y:7,z:5});
 const enemy=a.snapshot().actors.find(x=>x.npcClass);
 a.request("alice",{seq:1,type:"ability_begin",action:"sword_light"});
 a.tick(.1);
 assert.equal(a.snapshot().actors.find(x=>x.id===enemy.id).attributes.health,300);
});
check("original Unreal GAS captures source AttackPower at ability creation and reads live target DefensePower",()=>{
 const {Ability,Attributes,Progression}=source;
 const attackerStats=new Attributes(Progression.stats(1,"player"));
 const defenderStats=new Attributes(Progression.stats(1,"default"));
 const attackPower=attackerStats.get("attackPower");
 const defensePower=defenderStats.get("defensePower");
 const firstHP=defenderStats.get("health");
 const actors=new Map([
  ["hero",{stats:attackerStats,motion:{position:{x:0,y:7,z:0},heading:0},level:1}],
  ["goblin",{stats:defenderStats,npcClass:"NPC_Goblin_Level_01_C",
    motion:{position:{x:0,y:7,z:1.5},heading:0},level:1}]
 ]);
 const combat=new Ability(montages);
 assert.equal(combat.activate("hero",actors.get("hero"),"sword_light").ok,true);
 attackerStats.set("attackPower",attackPower*10);
 defenderStats.set("defensePower",defensePower*2);
 combat.tick(.1,actors);
 const expected=Progression.baseDamage("sword","light",1)*attackPower/
   (defensePower*2);
 assert.ok(Math.abs(defenderStats.get("health")-(firstHP-expected))<1e-6);
});
check("server source-static obstacle vetoes a would-be WeaponAttackNS contact",()=>{
 const geo={rayBlocked:()=>({blocked:true}),landscapeHeight:()=>7};
 const a=new Authority({spawn:{x:-1.3,y:7,z:-.1},
   waves,markers,combat:montages,strictCombat:true,geometry:geo});
 a.attach("alice","hero");
 const enemy=a.snapshot().actors.find(x=>x.npcClass);
 a.request("alice",{seq:1,type:"ability_begin",action:"sword_light"});
 a.tick(.1);
 assert.equal(a.snapshot().actors.find(x=>x.id===enemy.id).attributes.health,300);
 assert.equal(a.snapshot().combatEvents.length,0);
});
console.log("NorthStar strict source-timed GAS server contact: "+tests+" checks passed.");
