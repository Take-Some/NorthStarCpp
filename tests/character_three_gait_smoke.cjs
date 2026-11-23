"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const vm=require("node:vm");
const source=fs.readFileSync(
    "engine/northstarcpp/resources/sharedAssets/api/character/Character.js","utf8");
const motionSource=fs.readFileSync(
    "engine/northstarcpp/resources/sharedAssets/api/character/endorphin.js","utf8");
const actor={id:"101",position:{x:0,y:0,z:0}};
const poses=[];
let Controller=null;
let onAction=null;
const environment={
    NorthStar:{
        character:{
            registerController(klass){Controller=klass;},
            loadVisual(){},
            poseVisual(i,heading,label){poses.push(label);},
            hideVisual(){},
            clearVisual(){}
        },
        modules:{engine:{
            Scene:{get:()=>actor},
            Character:{on(name,callback){
                assert.equal(name,"action");
                onAction=callback;
                return ()=>{onAction=null;};
            }},
            Events:{available:()=>true},
            Camera:{available:()=>false,mode:()=> "third_person"}
        }}
    }
};
vm.runInNewContext(motionSource+
    "\nNorthStar.modules.engine.Endorphin=Endorphin;\n"+source,
    environment,{filename:"Character.js"});
assert.ok(Controller);
const assets=(names)=>({
    model:"characters/test/models/human.ydd",
    skeleton:"characters/test/models/human.ymt",
    material:"characters/test/materials/human.ymat",
    textures:"characters/test/textures/human.ytd",
    animations:names.map(name=>({name,source:"characters/test/animations/gait.ycd",clip:name}))
});
const names=["idle","walk","run","sprint","jump","fall"];
for (const model of [undefined, "", "  "]) {
    assert.throws(() => new Controller({resources: {...assets(names), model}}),
        /requires resources[.]model/);
}
const controller=new Controller({resources:assets(names),states:{
    idle:"idle",walking:"walk",running:"run",sprinting:"sprint",
    jumping:"jump",falling:"fall"
}});
controller.start(0);
function step(speed,count=8){
    for(let i=0;i<count;++i){
        actor.position.z+=speed*.1;controller.update(.1);
    }
}
step(1.48);assert.equal(poses.at(-1),"walk");
step(2.95);assert.equal(poses.at(-1),"run");
step(4.44);assert.equal(poses.at(-1),"sprint");
step(0);assert.equal(poses.at(-1),"idle");
const thirdPartyClips=["takeoff","airborne","recover","brace"];
const custom=new Controller({resources:assets([...names,...thirdPartyClips]),states:{
    jumping:"takeoff",falling:"airborne",landingHard:"recover",obstacleBrace:"brace"
}});
controller.stop();
custom.start(0);
onAction({pawn:"102",action:"obstacle",grounded:true,state:"idle"});
custom.update(.1);
assert.equal(poses.at(-1),"idle","another Pawn must not affect this visual");
onAction({pawn:"101",action:"obstacle",grounded:true,state:"idle"});
custom.update(.1);
assert.equal(poses.at(-1),"brace");
onAction({pawn:"101",action:"jump",grounded:false,state:"jumping"});
custom.update(.1);
assert.equal(poses.at(-1),"takeoff");
onAction({pawn:"101",action:"fall",grounded:false,state:"falling"});
custom.update(.1);
assert.equal(poses.at(-1),"airborne");
onAction({pawn:"101",action:"land",grounded:true,state:"idle",impactSpeed:8,fallDistance:4});
custom.update(.1);
assert.equal(poses.at(-1),"recover");
custom.stop();
assert.equal(onAction,null);
// Legacy characters with no explicit running/sprinting tracks remain valid.
actor.position.z=0;
const legacy=new Controller({resources:assets(["idle","walk","jump","fall"])});
legacy.start(0);step.call(null,0,1); // ensure controller remains isolated
actor.position.z+=4.44*.1;legacy.update(.1);
assert.equal(poses.at(-1),"walk");
legacy.stop();
console.log("PASS generic CharacterController: idle/walk/run/sprint with walk-only fallback");
