"use strict";
const fs=require("node:fs"),path=require("node:path"),assert=require("node:assert/strict");
const base=path.resolve(__dirname,"..","..","Projects","ActionRPG_NorthStar","assets");
const read=p=>fs.readFileSync(path.join(base,"scripts",p),"utf8");
const catalog=JSON.parse(fs.readFileSync(path.join(base,"data","actionrpg_original_gameplay.json"),"utf8"));
const {Authority}=new Function(read("rpg_core.js")+
 "\nconst ActionRPGOriginalData="+JSON.stringify(catalog)+";\n"+
 read("rpg_progression.js")+"\n"+read("rpg_replication.js")+
 "\nreturn ActionRPGReplication;")();
let tests=0;
function check(title,fn){fn();tests++;console.log("PASS",title);}
const server=new Authority({spawn:{x:13.80484375,y:7.019998188,z:-.451464844}});
server.attach("alice","alice_hero");server.attach("bob","bob_hero");
check("server owns source PlayerStart and 2 player transforms",()=>{
 const a=server.snapshot().actors;
 assert.equal(a.length,2);
 assert.equal(a[0].transform.position.x,13.80484375);
 assert.equal(a[0].transform.animation,"idle");
});
check("client can submit bounded input intent, not world coordinate",()=>{
 assert.equal(server.request("alice",{seq:1,type:"move_intent",x:0,z:1,heading:0}).ok,true);
 server.tick(.1);
 const a=server.snapshot().actors.find(x=>x.id==="alice_hero");
 assert.ok(Math.abs(a.transform.position.z-(-.451464844+.6))<1e-5);
 assert.equal(a.transform.animation,"run");
});
check("server enforces original source MoveSpeed (600 cm/s)",()=>{
 const before=server.snapshot().actors.find(x=>x.id==="alice_hero").transform.position.z;
 server.tick(.1);
 const now=server.snapshot().actors.find(x=>x.id==="alice_hero").transform.position.z;
 assert.ok(now-before<=.600001);
});
check("untrusted position and oversized intent are rejected",()=>{
 assert.equal(server.request("alice",{seq:2,type:"move_intent",
  x:0,z:1,heading:0,position:{x:99999}}).reason,"invalid_motion_fields");
 assert.equal(server.request("alice",{seq:3,type:"move_intent",x:50,z:2,heading:0}).reason,
  "invalid_motion_intent");
});
check("later valid stop intent halts character",()=>{
 assert.equal(server.request("alice",{seq:4,type:"move_intent",x:0,z:0,heading:0}).ok,true);
 server.tick(.1);
 assert.equal(server.snapshot().actors.find(x=>x.id==="alice_hero").transform.animation,"idle");
});
check("other client cannot overwrite actor's owner movement",()=>{
 const before=server.snapshot().actors.find(x=>x.id==="bob_hero").transform.position.z;
 server.request("alice",{seq:5,type:"move_intent",x:0,z:1,heading:0});
 server.tick(.1);
 assert.equal(server.snapshot().actors.find(x=>x.id==="bob_hero").transform.position.z,before);
});
check("network replays and bogus headings rejected",()=>{
 assert.equal(server.request("alice",{seq:5,type:"move_intent",x:0,z:1,heading:0}).reason,
  "replayed_or_out_of_order");
 assert.equal(server.request("alice",{seq:6,type:"move_intent",x:0,z:1,heading:1e9}).reason,
  "invalid_motion_intent");
});
console.log("NorthStar authoritative source-world player transform replication:",
 tests,"checks passed.");
