"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const source=fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/weapon/accessories.js"),"utf8");
const effects=new Map([
    ["laser",{kind:"laser",range:50,originLocal:{x:0,y:0,z:0},
        directionLocal:{x:0,y:0,z:1}}],
    ["flashlight",{kind:"flashlight",originLocal:{x:0,y:0,z:0}}],
    ["thermal",{kind:"thermal"}],
    ["scope",{kind:"optic"}]
]);
let socketValid=true;
let hit=true;
const calls=[],clears=[],rays=[];
const env={
    Scene:{attachmentPoint:(_index,local)=>
        socketValid?{x:2+local.x,y:4+local.y,z:6+local.z}:null},
    Collision:{raycast:(from,to,ignore)=>{
        rays.push({from,to,ignore});
        return hit?{index:19,fraction:.3,normal:{x:0,y:1,z:0}}:null;
    }},
    Weapon:{component:id=>({effect:effects.get(id)})},
    Logger:{warn:()=>{}}
};
vm.runInNewContext(source+"\nglobalThis.Accessories=WeaponAccessories;",env);
const A=env.Accessories;
assert.equal(A.supports("laser"),false);
const noProvider=A.update({ownerId:"player",weaponIndex:2,
    components:[{slot:"rail",id:"laser",active:true}]});
assert.equal(noProvider.supported,false);
const laser=A.traceLaser({weaponIndex:2,range:50});
assert.equal(laser.hasHit,true);
assert.equal(laser.hitIndex,19);
assert.equal(laser.distance,15);
assert.equal(laser.position.z,21);
assert.equal(rays.at(-1).ignore,-1);
hit=false;
assert.equal(A.traceLaser({weaponIndex:2,range:50}).position.z,56);
socketValid=false;
assert.equal(A.traceLaser({weaponIndex:2}),null,
    "Missing native socket never produces camera-relative fake dot");
socketValid=true;hit=true;
const handle=A.provide({
    laser:value=>calls.push({kind:"laser",...value}),
    flashlight:value=>calls.push({kind:"flashlight",...value}),
    optic:value=>calls.push({kind:"optic",...value}),
    thermal:value=>calls.push({kind:"thermal",...value}),
    clear:key=>clears.push(key)
});
assert.throws(()=>A.provide({clear() {}}),/already/);
const comps=[
    {slot:"rail",id:"laser",active:true},
    {slot:"light",id:"flashlight",active:true},
    {slot:"optic",id:"scope",active:true},
    {slot:"thermal",id:"thermal",active:false}
];
assert.equal(A.update({ownerId:"player",weaponIndex:2,
    components:comps,ignoreIndex:7}).updated,3);
assert.deepEqual(calls.map(c=>c.kind),["laser","flashlight","optic"]);
assert.equal(calls[0].pose.position.z,21);
assert.equal(rays.at(-1).ignore,7);
comps[0].active=false;
assert.equal(A.update({ownerId:"player",weaponIndex:2,
    components:comps}).updated,2);
assert.ok(clears.some(k=>k.endsWith(":rail")),
    "Deactivated laser releases its native visual handle");
comps[3].active=true;
assert.equal(A.update({ownerId:"player",weaponIndex:2,
    components:comps}).updated,3);
A.release("player");
assert.ok(clears.some(k=>k.endsWith(":thermal")));
assert.equal(handle.dispose(),true);
assert.equal(handle.dispose(),false);
assert.equal(A.supports("thermal"),false);
assert.throws(()=>A.traceLaser({weaponIndex:2,range:-1}),/Invalid/);
console.log("PASS weapon accessories: socket laser trace, physical hit, provider lifecycle/cleanup");
