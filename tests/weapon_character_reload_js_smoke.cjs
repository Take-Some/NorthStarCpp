"use strict";
// PlayerCharacterVisual runtime contract: reload is a one-shot CHARACTER YCD,
// synchronized to the currently equipped player weapon. No renderer mocks used.
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const source=fs.readFileSync(path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/character/player_visual.js"),"utf8");
const motion=fs.readFileSync(path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/character/endorphin.js"),"utf8");
const body=[];
const presentations=[];
const logs=[];
const pawn={id:"100",position:{x:0,y:0,z:0}};
const handWeapon={reloading:false};
const headings=[];
let equipped=true;
let yaw=0;
let mode="first_person";
let spawnCount=0;
const character={
  prefab:"prefabs/characters/abby.nprefab",
  firstPersonViewmodel:{forward:0.52,drop:0.24,right:0.12},
  states:{weaponReload:"reload_pistol"},
  resources:{animations:[
    {name:"idle",source:"characters/abby/animations/mm-explore.ycd",clip:"abby-mm-explore-idle"},
    {name:"walk_backward",source:"characters/abby/animations/mm-explore.ycd",clip:"backward"},
    {name:"reload_pistol",source:"animations/weapon/pistol/military-pistol.ycd",clip:"p-reload"}
  ]}
};
const ctx={
    Script:class {},
    Player:{enabled:true,index:0,paused:false,
      get inventory(){return {weapons:{equipped:equipped?"test.pistol":null}};},
      config:{character,weapon:{enabled:true,grip:{aimDownSights:{forward:0.52,drop:0.115}}}},
      motionState:()=>({grounded:true})},
    Camera:{mode:()=>mode,angles:()=>({yaw,pitch:0})},
    Input:{mouseDown:()=>true},
    WeaponController:{get activePlayer(){return equipped?handWeapon:null;}},
    WeaponEffects:{viewMotion:()=>({backMeters:0,armImpulse:0})},
    Scene:{findPawn:()=>pawn,findByName:()=>null,
      playAnimation:(index,clip,rate)=>body.push({index,clip,rate}),
      setVisualMode:(index,view,presentation)=>presentations.push({index,view,presentation})},
    Factory:{prefab:()=>{++spawnCount;return {alive:true,root:{
      index:91,setPosition:()=>{},setRotation:rotation=>headings.push(rotation.y*Math.PI/180)},
      destroy:()=>{}}}},
    Events:{scope:()=>({on:()=>{},dispose:()=>{}})},
    Logger:{info:value=>logs.push(value)},
    Math
};
vm.createContext(ctx);
vm.runInContext(motion+"\n"+source+"\nglobalThis.__Visual=PlayerCharacterVisual;",ctx,
                {filename:"player_visual.js"});
const actor=new ctx.__Visual();
const count=()=>body.length;
const current=()=>body.at(-1);
actor.start();
assert.equal(current().clip,
  "characters/abby/animations/mm-explore.ycd@abby-mm-explore-idle");
let before=count();
actor.update(.016);
assert.equal(count(),before,"Idle clip should not restart every frame");
handWeapon.reloading=true;
actor.update(.016);
assert.equal(count(),before+1,"The body reload must start exactly once");
assert.equal(current().clip,
  "animations/weapon/pistol/military-pistol.ycd@p-reload");
assert.equal(current().rate,1,"Reload must not inherit gait speed");
assert.equal(presentations.at(-1).presentation.ads,undefined,
             "ADS must release during weapon reload");
assert.equal(presentations.at(-1).presentation.weaponReload,true,
             "FPS reload must preserve original skinned arm visibility");
before=count();
actor.update(.016);
assert.equal(count(),before,"Body reload must never restart per frame");
mode="third_person";
actor.update(.016);
assert.equal(current().clip,
  "animations/weapon/pistol/military-pistol.ycd@p-reload");
assert.equal(count(),before,"Camera mode change must retain the same reload clip");
handWeapon.reloading=false;
actor.update(.016);
assert.equal(current().clip,
  "characters/abby/animations/mm-explore.ycd@abby-mm-explore-idle",
  "After completion/cancel, return to locomotion");
mode="first_person";
handWeapon.reloading=true;
actor.update(.016);
assert.equal(current().clip,
  "animations/weapon/pistol/military-pistol.ycd@p-reload",
  "A subsequent reload must start again after completion");
handWeapon.reloading=false;
actor.update(.016);
assert.equal(current().clip,
  "characters/abby/animations/mm-explore.ycd@abby-mm-explore-idle");
assert.equal(spawnCount,1,"Never duplicate the character for weapon actions");
assert.equal(logs.filter(x=>x.includes("body weapon reload")).length,2);

const angle=(value)=>Math.atan2(Math.sin(value),Math.cos(value));
yaw=.25;
actor.update(.016);
assert.equal(headings.at(-1),0,"Small armed turns remain within arm reach");
for(yaw of [.6,1.2,2.5,3.1,-3.12,-2.7]) {
  const old=headings.at(-1);
  actor.update(.016);
  assert.ok(Math.abs(angle(yaw-headings.at(-1)))<=.420001,
    "ADS rotates the body when the camera exceeds the arm envelope");
  assert.ok(Math.abs(angle(headings.at(-1)-old))<1.5,
    "Crossing the yaw boundary must use the short rotation");
}
yaw=0;
actor.update(.016);
pawn.position.z-=.14;
actor.update(.1);
assert.ok(current().clip.endsWith("@backward"),
  "Moving away from the aim direction should use the backward clip");
mode="third_person";
yaw=1.5;
actor.update(.016);
assert.ok(Math.abs(angle(yaw-headings.at(-1)))<=.700001,
  "Third-person armed turns also keep the weapon in front");
equipped=false;
const holsteredHeading=headings.at(-1);
yaw=holsteredHeading-.4;
actor.update(.1);
assert.equal(headings.at(-1),holsteredHeading,
  "An unarmed character can look around within the head range");
actor.stop();
console.log("PASS: reload, armed body turn, directional gait, yaw wrap, holster");
