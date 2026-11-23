"use strict";
const assert=require("node:assert/strict"),fs=require("node:fs"),
  path=require("node:path"),vm=require("node:vm");
const src=fs.readFileSync(path.join(__dirname,
  "../engine/northstarcpp/resources/sharedAssets/api/character/player_visual.js"),"utf8");
const motion=fs.readFileSync(path.join(__dirname,
  "../engine/northstarcpp/resources/sharedAssets/api/character/endorphin.js"),"utf8");
const destroyed=[],instances=[],played=[],angles=[],looks=[];
let cameraYaw=0,cameraPitch=0;
let character={prefab:"prefabs/characters/abby.nprefab",
 firstPersonViewmodel:{},states:{idle:"idle"},
 resources:{animations:[{name:"idle",source:"characters/abby/animations/mm-explore.ycd",
 clip:"abby-mm-explore-idle"}]}};
const pawn={id:"1",position:{x:0,y:0.9,z:-8}};
const ctx={
 Script:class {},
 Events:{scope(){return {on(){},dispose(){}}}},
 Player:{enabled:true,index:0,paused:false,
   get config(){return {character,weapon:{enabled:false}}},
   get inventory(){return {weapons:{equipped:null}}},
   motionState(){return {state:"idle",grounded:true}}},
 Scene:{findPawn(){return pawn},findByName(){return null},
   setVisualMode(){},playAnimation(i,clip){played.push([i,clip]);},
   setLookDirection(i,direction){looks.push([i,direction]);return true;}},
 Factory:{prefab(prefab,options){
   assert.equal(options.physics,"visual");
   let alive=true;
   const id=101+instances.length;
   const instance={prefab,
     root:{index:id,get alive(){return alive},setPosition(){},setRotation(yaw){angles.push(yaw.y);}},
     get alive(){return alive},
     destroy(){assert(alive);alive=false;destroyed.push(id);return 1}};
   instances.push(instance);return instance;
 }},
 Camera:{mode(){return "third_person"},angles(){return {yaw:cameraYaw,pitch:cameraPitch}}},
 WeaponController:{activePlayer:null},
 Input:{mouseDown(){return false}},
 WeaponEffects:{viewMotion(){return null}},
 Logger:{info(){}}
};
vm.createContext(ctx);
vm.runInContext(motion+"\n"+src+"\nthis.Visual=PlayerCharacterVisual;",ctx);
const view=new ctx.Visual();
view.start();
assert.equal(instances.length,1);
for(const id of ["ellie","isaac","abby"]){
 character={prefab:"prefabs/characters/"+id+".nprefab",
   firstPersonViewmodel:{},states:{idle:"idle"},
   resources:{animations:[{name:"idle",source:"characters/"+id+
     "/animations/idle.ycd",clip:"idle"}]}};
 view.update(1/60);
 assert.equal(instances.filter(x=>x.alive).length,1);
 assert.equal(instances.at(-1).prefab,character.prefab);
 assert.equal(destroyed.length,instances.length-1);
 assert.equal(played.at(-1)[0],instances.at(-1).root.index);
}
assert.deepEqual(pawn.position,{x:0,y:0.9,z:-8});
cameraYaw=-.65;
cameraPitch=.4;
for(let i=0;i<8;++i)view.update(.05);
assert.equal(angles.at(-1),0,"camera movement within head range leaves the torso still");
assert.ok(looks.at(-1)[1].x<-.5 && looks.at(-1)[1].y>.3,
   "neck/head follow camera yaw and pitch independently of the body");

const wrap=angle=>Math.atan2(Math.sin(angle),Math.cos(angle));
const bodyYaw=()=>angles.at(-1)*Math.PI/180;
const updateTurn=()=>{
 const before=bodyYaw();
 view.update(1/60);
 const movement=wrap(bodyYaw()-before);
 assert.ok(Math.abs(movement)<.038,"body turn is rate-limited");
 return movement;
};
cameraYaw=-1.6;
assert.ok(updateTurn()<0,"the torso starts after the head limit");
for(let i=0;i<110;++i)assert.ok(updateTurn()<=1e-6,"the torso follows the shorter arc");
assert.ok(Math.abs(wrap(cameraYaw-bodyYaw()))<.13,"the torso settles toward the gaze");

cameraYaw=3.13;
for(let i=0;i<10;++i)assert.ok(updateTurn()<0);
cameraYaw=-3.13;
for(let i=0;i<110;++i)assert.ok(updateTurn()<=1e-6,"the orbit angle wraps without a reversal");
assert.ok(Math.abs(wrap(cameraYaw-bodyYaw()))<.13);

cameraYaw=-2;
for(let i=0;i<22;++i)updateTurn();
cameraYaw=1.65;
for(let i=0;i<110;++i)assert.ok(updateTurn()<=1e-6,"a quick look the other way eases into reversal");
assert.ok(Math.abs(wrap(cameraYaw-bodyYaw()))<.13);

const beforeVertical=bodyYaw();
cameraYaw=0;
cameraPitch=Math.PI/2+.01;
for(let i=0;i<20;++i)updateTurn();
assert.equal(bodyYaw(),beforeVertical,"looking almost straight up does not spin the body");
cameraPitch=0;

pawn.position.x+=.15;
view.update(.05);
assert.ok(Math.abs(angles.at(-1)-90)<.001,"right travel faces +X");
pawn.position.x-=.15;
view.update(.05);
assert.ok(angles.at(-1)<=-45 && angles.at(-1)>=-135,"a reversal must face new travel immediately");
const last=angles.at(-1);
cameraYaw=bodyYaw();
pawn.position.z+=10;
view.update(.05);
assert.equal(angles.at(-1),last,"teleports must not change heading");
character={...character,headLook:false};
cameraYaw=wrap(bodyYaw()+1.3);
for(let i=0;i<20;++i)updateTurn();
assert.equal(angles.at(-1),last,"head-look opt-out also disables the idle torso turn");
view.stop();
assert.equal(instances.filter(x=>x.alive).length,0);
assert.equal(looks.at(-1)[1],null,"stopping clears the head direction");

character={...character,headLook:true,resources:{animations:[
 ...character.resources.animations,
 ...[-90,-45,45,90].map(degrees=>({name:"turn_"+degrees,source:"test.ycd",
   clip:"turn_"+degrees,turn:{degrees,begin:.1,end:.5,finish:.8}}))
]}};
cameraYaw=0;
const animated=new ctx.Visual();
animated.start();
const currentClip=()=>played.at(-1)[1];
cameraYaw=Math.PI*.56;
animated.update(1/60);
assert.equal(currentClip(),"test.ycd@turn_90");
assert.equal(bodyYaw(),0,"the anticipation pose plays before entity rotation");
for(let i=0;i<24;++i)animated.update(1/60);
assert.equal(currentClip(),"test.ycd@turn_90");
assert.ok(bodyYaw()>.6 && bodyYaw()<Math.PI/2);
for(let i=0;i<31;++i)animated.update(1/60);
assert.ok(Math.abs(bodyYaw()-Math.PI/2)<.001);
assert.ok(currentClip().endsWith("@idle"),"one-shot must finish and return to idle");

cameraYaw=bodyYaw()-1;
animated.update(1/60);
assert.equal(currentClip(),"test.ycd@turn_-45");
for(let i=0;i<52;++i)animated.update(1/60);
assert.ok(Math.abs(bodyYaw()-Math.PI/4)<.001);
assert.ok(currentClip().endsWith("@idle"));

cameraYaw=2.5;
animated.update(1/60);
assert.equal(currentClip(),"test.ycd@turn_90");
pawn.position.x+=.20;
animated.update(.05);
assert.ok(currentClip().endsWith("@idle"),"movement cancels the stationary turn clip");
animated.stop();
console.log("PASS visual lifecycle, head-limit turns and directional one-shot animation");
