// Character movement-facing regression. Uses the real shared runtime
// JavaScript rather than a reimplemented facing calculation.
"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const api=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const clips=["idle","walk","run","sprint","jump","fall"].map(name=>
    ({name,source:name+".ycd",clip:name}));
const states={idle:"idle",walking:"walk",running:"run",
    sprinting:"sprint",jumping:"jump",falling:"fall"};
function install(context,file,globalName,name) {
    vm.runInContext(fs.readFileSync(path.join(api,file),"utf8")+
        "\nthis."+globalName+"="+name+";",context,{filename:file});
}
function closeAngle(actual,expected,label) {
    const difference=Math.atan2(Math.sin(actual-expected),Math.cos(actual-expected));
    assert.ok(Math.abs(difference)<1e-5,
        label+": expected "+expected+", got "+actual);
}
function assertForward(actual,travel,label) {
    const difference=Math.atan2(Math.sin(actual-travel),Math.cos(actual-travel));
    assert.ok(Math.abs(difference)<=Math.PI/4+1e-5,
        label+": avatar forward vs physical trajectory = "+difference);
}
// Endorphin itself owns visual turn smoothing: it must ease 45/90 degree
// moves without ever putting the character into the back-facing hemisphere.
{
    const ctx={};
    vm.createContext(ctx);
    install(ctx,"character/endorphin.js","Motion","Endorphin");
    const controller=new ctx.Motion({}, {headingSeconds:.10,teleportSpeed:35});
    controller.sample({x:0,y:0,z:0},0);
    controller.sample({x:0,y:0,z:.3},.1);
    const first=controller.sample({x:.3,y:0,z:.3},.1);
    assert.ok(first.heading>0 && first.heading<Math.PI/2,
        "90-degree heading changed instantly instead of smoothly");
    assertForward(first.heading,Math.PI/2,"Initial eased 90-degree turn");
    const second=controller.sample({x:.6,y:0,z:.3},.1);
    assert.ok(second.heading>first.heading && second.heading<Math.PI/2,
        "Turn smoothing did not converge monotonically");
    const reversal=controller.sample({x:.3,y:0,z:.3},.1);
    assertForward(reversal.heading,-Math.PI/2,"Full 180-degree reversal");
    console.log("PASS Endorphin eased 90-degree turn, convergence and 180-degree guard");
}
// A normal NPC is driven by shared CharacterController and Endorphin.
// The scene position stands in for observed Jolt/NavMesh displacement.
{
    const actor={id:"npc-01",index:42,position:{x:0,y:0,z:0}};
    const poses=[];
    let Controller=null;
    const engine={Scene:{get:index=>index===42?actor:null},
        Camera:{available:()=>false},Events:{available:()=>false}};
    const ctx={NorthStar:{modules:{engine},character:{
        registerController:controller=>Controller=controller,
        loadVisual(){},poseVisual:(...args)=>poses.push(args),
        hideVisual(){},clearVisual(){}
    }}};
    vm.createContext(ctx);
    install(ctx,"character/endorphin.js","TestEndorphin","Endorphin");
    engine.Endorphin=ctx.TestEndorphin;
    vm.runInContext(fs.readFileSync(path.join(api,"character/Character.js"),"utf8"),
        ctx,{filename:"Character.js"});
    assert.equal(typeof Controller,"function");
    const npc=new Controller({resources:{
        model:"npc.ydd",material:"npc.ymat",textures:"npc.ytd",
        skeleton:"npc.ymt",animations:clips},
        states,tuning:{teleportSpeed:35}});
    npc.start(42);
    function move(x,z,wanted,label) {
        actor.position={x,y:0,z};
        npc.update(.1);
        assertForward(poses.at(-1)[1],wanted,label);
        closeAngle(npc.state().heading,poses.at(-1)[1],label+" state");
    }
    move(0,.3,0,"NPC forward +Z");
    move(0,0,Math.PI,"NPC reverses -Z without backpedal");
    move(.3,0,Math.PI/2,"NPC steers +X");
    move(0,0,-Math.PI/2,"NPC steers -X");
    npc.update(.1);
    closeAngle(poses.at(-1)[1],npc.state().heading,"Stationary heading held");
    npc.stop();
    console.log("PASS NPC 4-way locomotion and stationary facing");
}
// The active player uses the same travel tangent, but its model may use
// a -Z authoring basis (woman_base). Aiming and camera orbit are independent.
{
    const visualRotations=[],headDirections=[];
    const actor={alive:true,index:7,setRotation(value){visualRotations.push(value);},
        setPosition(){}};
    const pawn={id:7,position:{x:0,y:0,z:0}};
    let cameraYaw=Math.PI,aiming=true;
    const character={prefab:"prefabs/characters/female_urban_01.nprefab",
        entityName:"SkeletalMesh",initialHeading:0,
        presentation:{yawSign:1,yawOffsetDegrees:180},
        firstPersonViewmodel:{},resources:{animations:clips},states};
    const ctx={
        Script:class Script {},
        Player:{enabled:true,index:0,entityId:7,paused:false,
            inventory:{weapons:{equipped:"pistol"}},
            config:{character,weapon:{enabled:true}},
            motionState:()=>({grounded:true})},
        Factory:{prefab:()=>{throw Error("Must reuse native authored character");}},
        Scene:{findPawn:()=>pawn,
            findByName:name=>name==="SkeletalMesh"?{parent:7}:null,
            handleByName:()=>actor,setVisualMode(){},
            setLookDirection:(index,d)=>{headDirections.push(d);return true;},
            playAnimation(){},setAnimationGraph(){},setAnimationGraphParameter(){}},
        Camera:{mode:()=>"first_person",angles:()=>({yaw:cameraYaw,pitch:0})},
        Input:{mouseDown:()=>aiming},
        Physics:{ragdollState:()=>({active:false,requested:false})},
        WeaponController:{activePlayer:null},
        WeaponEffects:{viewMotion:()=>({backMeters:0,armImpulse:0})},
        Events:{scope:()=>({on(){},dispose(){}})},
        Logger:{info(){},warn(){}}
    };
    vm.createContext(ctx);
    install(ctx,"character/endorphin.js","TestEndorphin","Endorphin");
    ctx.Endorphin=ctx.TestEndorphin;
    install(ctx,"character/locomotion_direction.js","TestSelector",
            "LocomotionDirectionSelector");
    ctx.LocomotionDirectionSelector=ctx.TestSelector;
    install(ctx,"character/player_visual.js","TestVisual","PlayerCharacterVisual");
    const view=new ctx.TestVisual();
    view.update(.016);
    function move(x,z,physicalYaw,label) {
        pawn.position={x,y:0,z};
        view.update(.1);
        const display=visualRotations.at(-1);
        assert.ok(display,label+" never wrote rotation");
        // A -Z model needs a 180-degree offset but must NOT invert X yaw.
        // Compare the actual model's world-forward direction to velocity;
        // this detects the former left/right mirror even when a turn is eased.
        const modelForward=Math.atan2(
            Math.sin(display.y*Math.PI/180-Math.PI),
            Math.cos(display.y*Math.PI/180-Math.PI));
        assertForward(modelForward,physicalYaw,label+" model forward");
        assert.ok(headDirections.length>0,label+" head look was not set");
        const look=headDirections.at(-1);
        assert.ok(Math.hypot(look.x,look.z)>.5,label+" invalid look direction");
        assertForward(Math.atan2(look.x,look.z),physicalYaw,
            label+" head must look forward, not back toward the camera");
    }
    move(0,.3,0,"Player +Z while camera looks -Z");
    move(0,0,Math.PI,"Player -Z reversal");
    cameraYaw=0;
    move(.3,0,Math.PI/2,"Player +X while aiming +Z");
    aiming=false;
    move(0,0,-Math.PI/2,"Player -X without ADS");
    // Tests are tied to the canonical native female profile; a future
    // importer cannot silently restore the old mirrored yawSign=-1.
    const profile=fs.readFileSync(path.join(api,
        "../characters/female_urban_01/character.xml"),"utf8");
    assert.match(profile,/<Presentation[^>]*forwardAxis="-Z"[^>]*yawSign="1"/,
        "Female authoring basis must preserve left/right yaw sign");
    view.stop();
    console.log("PASS Player physical 4-way facing independent of ADS and camera");
}
console.log("PASS NorthStar shared Character/NPC forward-facing contract");
