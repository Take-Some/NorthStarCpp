"use strict";
// Runtime contract regression: real PlayerCharacterVisual must issue
// the correct native YCD when Jolt movement changes state.
const assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const shared=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const api=path.join(shared,"api");
const profile=fs.readFileSync(path.join(shared,"characters/female_urban_01/character.xml"),"utf8");
const library=fs.readFileSync(path.join(shared,
  "characters/humanoid/variants/female_urban_01/animations/animations.xml"),"utf8");
const states={};
for(const [,key,val] of profile.matchAll(/\b(?!version|prefab|resourceOwner|model|skeleton|material|textures|animationLibrary|assembly|walkSpeed|runSpeed|sprintSpeed|walkToRun|runToSprint|movementThreshold|hysteresis|smoothingSeconds)([a-zA-Z_]+)="([^"]+)"/g))
  if(!["Character","Resources","Locomotion"].includes(key))states[key]=val;
const animations=[...library.matchAll(/<Animation name="([^"]+)" source="([^"]+)" clip="([^"]+)"/g)]
 .map(([,name,source,clip])=>({name,source,clip}));
assert.equal(animations.length,12);
const configs=[["idle","idle"],["walking","walk"],["running","run"],
 ["sprinting","sprint"],["jumping","jump"],["falling","fall"],
 ["landingSoft","land_soft"]];
for(const [role,label] of configs)assert.equal(states[role],label);
const played=[];
let actualActorYaw=0;
const actor={alive:true,index:7,setRotation({y}){actualActorYaw=y;},setPosition(){}};
const pawn={id:1,position:{x:0,y:0,z:0}};
let speed=0,vx=0,vz=0,cameraYaw=0,grounded=true,nativeState="idle",landed=false;
const sandbox={
 Script:class{},
 Player:{
  enabled:true,index:0,paused:false,inventory:{weapons:{equipped:null}},
  config:{character:{
    prefab:"prefabs/characters/female_urban_01.nprefab",
    entityName:"SkeletalMesh",headLook:false,
    presentation:{forwardAxis:"-Z",yawSign:-1,yawOffsetDegrees:180},
    firstPersonViewmodel:{},states,resources:{animations},
    locomotion:{walkSpeed:1.48,runSpeed:2.95,sprintSpeed:4.44,
      movementThreshold:.2,walkToRun:2.215,runToSprint:3.695,
      smoothingSeconds:.12,hysteresis:.18}},
    weapon:{enabled:false}},
  motionState:()=>({pawn:1,grounded,state:nativeState,landed,
    impactSpeed:2,fallDistance:.4,
    velocity:{x:vx,y:0,z:vz||speed},relativeVelocity:{x:vx,y:0,z:vz||speed}})
 },
 Factory:{prefab(){throw new Error("Should use authored scene SkeletalMesh");}},
 Scene:{
  findPawn:()=>pawn,
  findByName:()=>({parent:1}),
  handleByName:()=>actor,
  setVisualMode(){},playAnimation(id,ref,rate){
    assert.equal(id,7);assert(Number.isFinite(rate)&&rate>0);
    played.push(ref);return true;},
  setAnimationGraph(){},setAnimationGraphParameter(){},setLookDirection(){}
 },
 Physics:{ragdollState:()=>({active:false,requested:false})},
 Camera:{mode:()=>"third_person",angles:()=>({yaw:cameraYaw,pitch:0})},
 Input:{mouseDown:()=>false},Events:{scope:()=>({on(){},dispose(){}})},
 Logger:{info(){},warn(){}},WeaponController:class {static activePlayer=null;}
};
vm.createContext(sandbox);
for(const [file,cls] of [
 ["character/endorphin.js","Endorphin"],
 ["character/locomotion_direction.js","LocomotionDirectionSelector"],
 ["character/player_visual.js","PlayerCharacterVisual"]]){
 const source=fs.readFileSync(path.join(api,file),"utf8");
 vm.runInContext(source+"\nthis."+cls+"="+cls+";",sandbox,{filename:file});
}
const visual=new sandbox.PlayerCharacterVisual();
const step=(newSpeed,onGround=true,state="idle",hasLanded=false)=>{
 speed=newSpeed;grounded=onGround;nativeState=state;landed=hasLanded;
 visual.update(.10);
 const latest=played.at(-1);
 assert(latest,"scene should have a native YCD selection");
 return latest.slice(latest.lastIndexOf("/")+1);
};
assert.equal(step(0),"idle.ycd@idle");
assert(Math.abs(actualActorYaw-180)<.01,
    "woman_base source face -Z must be presented facing +Z at physical heading zero");
const seenForward=()=>({
    x:Math.sin(actualActorYaw*Math.PI/180),
    z:-Math.cos(actualActorYaw*Math.PI/180)
});
assert.equal(step(1.4),"walk.ycd@walk");
assert.equal(step(3.0),"run.ycd@run");
assert.equal(step(4.4),"sprint.ycd@sprint");
assert.equal(step(3.0,false,"jumping"),"jump.ycd@jump");
assert.equal(step(2.0,false,"falling"),"fall.ycd@fall");
assert.equal(step(.2,true,"falling",true),"land_soft.ycd@land_soft");
for(let i=0;i<7;++i)step(0);
assert.equal(played.at(-1).slice(-13),"idle.ycd@idle");
// Real movement must rotate the visual actor even if the original
// motion catalog has no specially tagged turn-in-place YCD.
// Before the fix, PlayerCharacterVisual kept returning previousYaw=0.
vx=1.4;vz=0;cameraYaw=Math.PI; // camera points backward; pawn travels right
for(let i=0;i<4;++i)step(1.4);
assert(seenForward().x>.55,
    "rendered face must point toward +X as the Pawn moves right (not camera yaw)");
vx=0;vz=-1.4;cameraYaw=0;
for(let i=0;i<5;++i)step(1.4);
assert(seenForward().z<-.65,
    "rendered face must point toward -Z as the Pawn moves backward");
vx=0;vz=0;cameraYaw=0;
visual.stop();
console.log("PASS native female Endorphin idle -> walk -> run -> sprint -> jump -> fall -> land -> idle");
