"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const root=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar","assets");
const sources=fs.readFileSync(path.join(root,"scripts","rpg_core.js"),"utf8")+"\n"+
              "const ActionRPGOriginalData = "+
              fs.readFileSync(path.join(root,"data","actionrpg_original_gameplay.json"),"utf8").trim().replace(/;\s*$/,"")+
              ";\n"+
              fs.readFileSync(path.join(root,"scripts","rpg_progression.js"),"utf8")+
              "\nreturn {ActionRPG,ActionRPGProgression};";
const {ActionRPG,ActionRPGProgression:RPG}=new Function(sources)();
let passed=0;
function check(name,fn){fn();++passed;console.log("PASS",name);}
check("original first level player stats",()=>{
    assert.deepEqual({...RPG.stats(1,"player")},{
        maxHealth:1000,maxMana:100,attackPower:1,defensePower:1,
        moveSpeed:600,health:1000,mana:100});
});
check("original player level 10 stats",()=>{
    assert.deepEqual({...RPG.stats(10,"player")},{
        maxHealth:2800,maxMana:100,attackPower:1.9,defensePower:1,
        moveSpeed:600,health:2800,mana:100});
});
check("original default NPC level 1 stats",()=>{
    assert.deepEqual({...RPG.stats(1,"default")},{
        maxHealth:300,maxMana:0,attackPower:1,defensePower:1,
        moveSpeed:200,health:300,mana:0});
});
check("authentic Sword attack progression",()=>{
    assert.equal(RPG.baseDamage("sword","light",1),100);
    assert.equal(RPG.baseDamage("sword","light",2),125);
    assert.equal(RPG.baseDamage("sword","heavy",10),750);
});
check("authentic Hammer attack progression",()=>{
    assert.equal(RPG.baseDamage("hammer","light",1),200);
    assert.equal(RPG.baseDamage("hammer","heavy",10),500);
});
check("original DamageExecution snapshot",()=>{
    const attacker=new ActionRPG.Attributes(RPG.stats(3,"player"));
    const target=new ActionRPG.Attributes(RPG.stats(3,"default"));
    const hit=RPG.damageSpec(attacker,"sword","medium",3,["Attack.Melee"]);
    attacker.set("attackPower",10);
    assert.equal(target.receiveDamage(hit),360);
    assert.equal(target.get("health"),340);
});
check("five wave definitions source time and unresolved Blueprint class",()=>{
    const waves=RPG.waves();
    assert.equal(waves.length,5);
    assert.equal(waves[0].durationSeconds,60);
    assert.equal(waves[0].groups.reduce((n,x)=>n+x.count,0),5);
    assert.ok(waves.every(w=>w.groups.every(g=>g.hasSpawnableEnemyClass===false)));
});
check("exact 11 source Enhanced Input actions",()=>{
    const a=RPG.inputActions();
    assert.equal(Object.keys(a).length,11);
    assert.match(a.IA_Move.value_type,/AXIS2D/);
    assert.match(a.IA_Look.value_type,/AXIS2D/);
});
check("invalid original levels and table names fail closed",()=>{
    assert.throws(()=>RPG.stats(11,"player"),RangeError);
    assert.throws(()=>RPG.stats(0,"default"),RangeError);
    assert.throws(()=>RPG.baseDamage("spear","light",1),TypeError);
    assert.throws(()=>RPG.baseDamage("sword","ultimate",1),TypeError);
});
console.log("ActionRPG source gameplay tables: "+passed+" tests passed.");
