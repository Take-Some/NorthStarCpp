"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path");
const root=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar","assets");
const read=(p)=>fs.readFileSync(path.join(root,"scripts",p),"utf8");
const catalog=JSON.parse(fs.readFileSync(path.join(root,"data","actionrpg_original_gameplay.json"),"utf8"));
const load=new Function(read("rpg_core.js")+"\n"+
    "const ActionRPGOriginalData="+JSON.stringify(catalog)+";\n"+
    read("rpg_progression.js")+"\n"+read("rpg_replication.js")+
    "\nreturn {ActionRPG,ActionRPGProgression,ActionRPGReplication};");
const {ActionRPGReplication:{Authority}}=load();
let checked=0;
function test(description,fn){fn();console.log("PASS "+description);checked++;}
function session(){
    const x=new Authority();
    x.attach("alice","hero",{level:1,archetype:"player"});
    x.attach("bob","gruntling",{level:1,archetype:"default"});
    return x;
}
test("server owns original starting health",()=>{
    const world=session().snapshot();
    assert.equal(world.actors.find(x=>x.id==="hero").attributes.health,1000);
    assert.equal(world.actors.find(x=>x.id==="gruntling").attributes.health,300);
});
test("server computes Sword damage, not client",()=>{
    const game=session();
    const reply=game.request("alice",{seq:1,type:"attack",weapon:"sword",
        attack:"light",targetId:"gruntling"});
    assert.deepEqual([reply.ok,reply.damage,reply.targetHealth],[true,100,200]);
});
test("replayed sequence does not apply double damage",()=>{
    const game=session();
    const command={seq:1,type:"attack",weapon:"sword",attack:"light",targetId:"gruntling"};
    assert.equal(game.request("alice",command).damage,100);
    assert.equal(game.request("alice",command).reason,"replayed_or_out_of_order");
    assert.equal(game.snapshot().actors.find(x=>x.id==="gruntling").attributes.health,200);
});
test("client cannot submit damage/health or self-hit",()=>{
    const game=session();
    assert.equal(game.request("alice",{seq:1,type:"attack",weapon:"sword",
        attack:"light",targetId:"gruntling",damage:999999}).reason,"invalid_attack_fields");
    assert.equal(game.request("alice",{seq:2,type:"attack",weapon:"sword",
        attack:"light",targetId:"hero"}).reason,"self_attack_forbidden");
});
test("unknown client and invalid weapon rejected",()=>{
    const game=session();
    assert.equal(game.request("impostor",{seq:1,type:"snapshot"}).reason,"unknown_session");
    assert.equal(game.request("alice",{seq:1,type:"attack",weapon:"illegal",
        attack:"heavy",targetId:"gruntling"}).reason,"unrecognized_attack");
});
test("out-of-order sequence rejected and future valid command accepted",()=>{
    const game=session();
    assert.equal(game.request("alice",{seq:12,type:"snapshot"}).ok,true);
    assert.equal(game.request("alice",{seq:11,type:"snapshot"}).reason,"replayed_or_out_of_order");
    assert.equal(game.request("alice",{seq:13,type:"snapshot"}).ok,true);
});
test("defeat is authoritative and cannot attack after death",()=>{
    const game=session();
    game.request("alice",{seq:1,type:"attack",weapon:"hammer",attack:"heavy",targetId:"gruntling"});
    assert.equal(game.snapshot().actors.find(x=>x.id==="gruntling").attributes.health,0);
    assert.equal(game.request("bob",{seq:1,type:"attack",weapon:"sword",
        attack:"light",targetId:"hero"}).reason,"source_dead");
});
test("session lifetime and monotonic ticks",()=>{
    const game=session();
    game.tick(.1);
    assert.equal(game.snapshot().time,.1);
    assert.throws(()=>game.tick(-.1));
    assert.throws(()=>game.tick(99));
    assert.equal(game.detach("bob"),true);
    assert.equal(game.clientCount,1);
});
console.log("ActionRPG authoritative replication core: "+checked+" tests passed.");
