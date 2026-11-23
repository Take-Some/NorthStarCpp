"use strict";
// The generic CharacterController must not rotate NPCs or possessed Pawns
// toward camera/velocity without an authored turn-in-place animation.
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const assert=require("node:assert/strict");
const root=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const clips=["idle","walk","run","sprint","jump","fall",
    "run_strafe_right","walk_backward"].map(name=>({name,source:"test.ycd",clip:name}));
clips.push({name:"turn_right_90",source:"test.ycd",clip:"turn_right_90",
    turn:{degrees:90,begin:.067,end:.68,finish:1.40}});
clips.push({name:"turn_left_90",source:"test.ycd",clip:"turn_left_90",
    turn:{degrees:-90,begin:.067,end:.68,finish:1.40}});
clips.push({name:"turn_move_right_90_run",source:"test.ycd",clip:"turn_move_right_90_run",
    turn:{degrees:90,begin:.14,end:1.57,finish:1.78}});
clips.push({name:"turn_move_left_90_run",source:"test.ycd",clip:"turn_move_left_90_run",
    turn:{degrees:-90,begin:.11,end:1.24,finish:1.41}});
let velocity={x:0,y:0,z:0};
const poses=[];
let Controller;
const actor={id:"1",position:{x:0,y:0,z:0}};
const sandbox={NorthStar:{
    modules:{engine:{Scene:{get:()=>actor},
        Camera:{available:()=>false},
        Events:{available:()=>false}}},
    character:{
        registerController(type){Controller=type;},
        loadVisual(){},clearVisual(){},hideVisual(){},
        poseVisual(index,yaw,clip){poses.push({index,yaw,clip});}
    }
}};
vm.createContext(sandbox);
const endorphin=fs.readFileSync(path.join(root,"character/endorphin.js"),"utf8");
vm.runInContext(endorphin+"\nthis.EndorphinClass=Endorphin;",sandbox);
sandbox.NorthStar.modules.engine.Endorphin=sandbox.EndorphinClass;
const code=fs.readFileSync(path.join(root,"character/Character.js"),"utf8");
vm.runInContext(code,sandbox);
assert.equal(typeof Controller,"function");
const controller=new Controller({
    resources:{model:"a.ydd",skeleton:"a.ymt",
        material:"a.ymat",textures:"a.ytd",animations:clips},
    states:{idle:"idle",walking:"walk",running:"run",sprinting:"sprint",
        jumping:"jump",falling:"fall"},
    initialHeading:0,
    motionState:()=>({grounded:true,velocity})
});
const dt=1/60;
controller.start(0);
assert.equal(poses.at(-1).yaw,0);
velocity={x:3,y:0,z:0};
for(let i=0;i<155;i++)controller.update(dt);
assert.ok(poses.some(v=>v.clip==="turn_move_right_90_run"),
    "Locomotion must request authored footwork to face +X");
assert.ok(Math.abs(controller.state().heading-Math.PI/2)<.02,
    "Generic character must face movement +X after stepping");
velocity={x:0,y:0,z:-3};
for(let i=0;i<155;i++)controller.update(dt);
assert.ok(Math.abs(Math.abs(controller.state().heading)-Math.PI)<.04,
    "Generic character must step around to face reverse travel");
velocity={x:0,y:0,z:0};
for(let i=0;i<50;i++)controller.update(dt);
for(let i=1;i<poses.length;i++) {
    if(Math.abs(poses[i].yaw-poses[i-1].yaw)>1e-6)
        assert.ok(poses[i].clip.startsWith("turn_"),
            "Root yaw changed without a matching turn animation");
}
assert.ok(Math.abs(controller.state().heading)>3,
    "The authored footwork should finish aligned with reverse movement");
controller.stop();
// Rigs without turns must not rotate at all even after direction changes.
const noTurns=new Controller({
    resources:{model:"b.ydd",skeleton:"b.ymt",
        material:"b.ymat",textures:"b.ytd",
        animations:clips.filter(c=>!c.turn)},
    states:{idle:"idle",walking:"walk",running:"run",sprinting:"sprint",
        jumping:"jump",falling:"fall"},
    motionState:()=>({grounded:true,velocity})
});
const begin=poses.length;
noTurns.start(0);
velocity={x:0,y:0,z:-3};
for(let i=0;i<40;i++)noTurns.update(dt);
velocity={x:0,y:0,z:0};
for(let i=0;i<110;i++)noTurns.update(dt);
assert.ok(poses.slice(begin).every(v=>Math.abs(v.yaw)<1e-8),
    "A rig with no turn clips must never fall back to mesh rotation");
noTurns.stop();
console.log("PASS generic CharacterController: keyed turn-only yaw, strafe, reverse, and no-turn rigs");
