"use strict";
// Script API regression: handedness, rate-limited head/neck steering,
// frame-rate independence and armed-body yaw constraints.
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const api=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const source=["character/endorphin.js","character/locomotion_direction.js","character/player_visual.js"]
    .map(file=>fs.readFileSync(path.join(api,file),"utf8")).join("\n");

function wrap(v){return Math.atan2(Math.sin(v),Math.cos(v));}
function heading(v){return Math.atan2(v.x,v.z);}
function create(dt,withTurns=false) {
    const camera={yaw:.8,pitch:0};
    const recorded=[],rotations=[],playback=[];
    const pawn={id:"1",position:{x:0,y:0,z:0}};
    let armed=false,aiming=false,reloading=false,mode="third_person";
    let velocity={x:0,y:0,z:0};
    let live=true,denyTurns=false,ragdoll=false;
    const actor={index:17,get alive(){return live;},
        setPosition(){},
        setRotation(r){rotations.push(r.y*Math.PI/180);}};
    const ctx={
        Script:class {},
        Player:{enabled:true,index:0,paused:false,
            config:{character:{
                prefab:"prefabs/characters/test.nprefab",
                initialHeading:0,
                resources:{animations:[{name:"idle",source:"test.ycd",clip:"idle"},
                    ...(withTurns?[{
                        name:"turn_right_90",source:"test.ycd",clip:"turn_right_90",
                        turn:{degrees:90,begin:.08,end:.68,finish:1.4}
                    },{
                        name:"turn_left_90",source:"test.ycd",clip:"turn_left_90",
                        turn:{degrees:-90,begin:.08,end:.68,finish:1.4}
                    },{
                        name:"turn_move_right_90_run",source:"test.ycd",
                        clip:"turn_move_right_90_run",
                        turn:{degrees:90,begin:.14,end:1.57,finish:1.78}
                    },{
                        name:"turn_move_left_90_run",source:"test.ycd",
                        clip:"turn_move_left_90_run",
                        turn:{degrees:-90,begin:.11,end:1.24,finish:1.41}
                    },{
                        name:"run_strafe_right",source:"test.ycd",clip:"run_strafe_right"
                    },{
                        name:"walk_strafe_right",source:"test.ycd",clip:"walk_strafe_right"
                    },{
                        name:"run_backward",source:"test.ycd",clip:"run_backward"
                    }]:[])]}
            }},
            inventory:{weapons:{equipped:null}},
            motionState:()=>({grounded:true,velocity})},
        Physics:{ragdollState:()=>({
            requested:ragdoll,active:ragdoll,getupRequested:false
        })},
        Scene:{
            findPawn:()=>pawn,findByName:()=>null,
            setLookDirection:(_index,direction)=>{
                recorded.push(direction&&{...direction});return true;},
            setVisualMode(){},playAnimation(_index,clip){
                playback.push(clip);
                if(denyTurns && clip.includes("turn_"))return false;
            }
        },
        Factory:{prefab:()=>({root:actor,get alive(){return live;},
            destroy(){live=false;}})},
        Camera:{angles:()=>({...camera}),mode:()=>mode},
        WeaponController:{get activePlayer(){
            return armed?{reloading}:null;}},
        WeaponEffects:{viewMotion:()=>null},
        Input:{mouseDown:()=>aiming},
        Logger:{info(){},warn(){}},
        Events:{scope:()=>({on(){},dispose(){}})}
    };
    vm.runInNewContext(source+"\nthis.Visual=PlayerCharacterVisual;",ctx);
    const visual=new ctx.Visual();
    const update=(delta=dt)=>visual.update(delta);
    return {camera,recorded,rotations,playback,visual,update,
        setArmed(v){armed=v;},setAiming(v){aiming=v;},
        setReloading(v){reloading=v;},setVelocity(v){velocity=v;},
        setMode(v){mode=v;},
        setHeadLook(v){ctx.Player.config.character.headLook=v;},
        setDenyTurns(v){denyTurns=v;},setRagdoll(v){ragdoll=v;}};
}

for(const hz of [30,60,120]) {
    const dt=1/hz, test=create(dt);
    // The bootstrap pose is neutral, even when the camera starts offset.
    test.visual.start();
    assert.ok(Math.abs(heading(test.recorded.at(-1)))<1e-8,
        "No instantaneous head snap on start at "+hz+"Hz");
    let previous=heading(test.recorded.at(-1));
    for(let i=0;i<hz;i++){
        test.update();
        const now=heading(test.recorded.at(-1));
        assert.ok(now>=previous-1e-6,`Head should track positive yaw: hz=${hz} i=${i} now=${now} previous=${previous} body=${test.rotations.at(-1)}`);
        assert.ok(wrap(now-previous)<=2.4*dt+1e-5,
            "Head turn exceeds bounded angular velocity at "+hz+"Hz");
        previous=now;
    }
    assert.ok(Math.abs(previous-.8)<.03,
        "Positive yaw failed to converge at "+hz+"Hz");
    test.camera.yaw=-.8;
    for(let i=0;i<hz;i++){
        test.update();
        const now=heading(test.recorded.at(-1));
        assert.ok(now<=previous+1e-6,
            "Reversing gaze must cross neutral without a jump");
        assert.ok(Math.abs(wrap(now-previous))<=2.4*dt+1e-5);
        previous=now;
    }
    assert.ok(Math.abs(previous+.8)<.03,
        "Negative yaw failed to converge at "+hz+"Hz");
    test.camera.pitch=.4;
    for(let i=0;i<hz;i++)test.update();
    assert.ok(test.recorded.at(-1).y>.3,
        "Head pitch must follow positive camera pitch");
    test.camera.pitch=-.4;
    for(let i=0;i<hz;i++)test.update();
    assert.ok(test.recorded.at(-1).y<-.3,
        "Head pitch must follow negative camera pitch");
    test.visual.stop();
    assert.equal(test.recorded.at(-1),null,"Look target must clear on stop");
}

// Turn-in-place uses an authored footwork clip, never instant mesh yaw.
const armed=create(1/60,true);
armed.visual.start();
armed.setArmed(true);
armed.setMode("first_person");
armed.setAiming(true);
armed.camera.yaw=1.5;
for(let i=0;i<16;i++)armed.update();
assert.ok(armed.playback.at(-1).includes("turn_right_90"),
    "ADS must play a stepping turn, not only rotate the mesh");
assert.ok(Math.abs(armed.rotations.at(-1))<1e-8,
    "The torso must not rotate immediately when the camera changes");
for(let i=0;i<3;i++)armed.update();
assert.ok(Math.abs(armed.rotations.at(-1))<1e-8,
    "Feet must prepare to step before the character pivots");
for(let i=0;i<90;i++)armed.update();
assert.ok(armed.rotations.at(-1)>.8,
    "The animated step should carry the actor around");
assert.ok(armed.rotations.at(-1)<Math.PI/2+.001,
    "Step rotation must not overshoot the clip");
armed.setHeadLook(false);
armed.update();
assert.equal(armed.recorded.at(-1),null,
    "Disabling head look must release native neck IK");
for(let i=0;i<50;i++)armed.update();
assert.ok(Math.abs(wrap(armed.rotations.at(-1)-Math.PI/2))<1e-5,
    "90-degree foot turn must settle at its authored final angle");
assert.ok(Math.abs(wrap(armed.camera.yaw-armed.rotations.at(-1)))<.42,
    "After the step the weapon is within the ADS yaw limit");
armed.visual.stop();

// Unarmed standing gaze also uses the same authored footwork.
const standing=create(1/60,true);
standing.visual.start();
standing.update();
assert.ok(!standing.playback.some(s=>s.includes("turn_")),
    "Small gaze changes must move the head, not the feet");
standing.camera.yaw=1.6;
for(let i=0;i<15;i++)standing.update();
assert.ok(standing.playback.at(-1).includes("turn_right_90"),
    "Unarmed stationary turn must select footwork");
assert.ok(Math.abs(standing.rotations.at(-1))<1e-8,
    "Unarmed turn should not snap the root");
standing.visual.stop();

// Missing turn-in-place clips never fall back to a feet-sliding pivot.
const missing=create(1/60);
missing.visual.start();
missing.setArmed(true);
missing.setMode("first_person");
missing.setAiming(true);
missing.camera.yaw=2;
for(let i=0;i<100;i++)missing.update();
assert.ok(missing.rotations.every(a=>Math.abs(a)<1e-8),
    "Missing footwork must not silently rotate the idle mesh");
missing.setVelocity({x:3,y:0,z:0});
for(let i=0;i<130;i++)missing.update();
assert.ok(missing.rotations.some(a=>Math.abs(a)>.05),
    "Physical movement heading must remain active without turn clips");
missing.visual.stop();

// Travel owns body yaw; camera owns head yaw and pitch, including motion.
const moving=create(1/60,true);
moving.visual.start();
moving.camera.yaw=0;
moving.camera.pitch=.4;
moving.setVelocity({x:3,y:0,z:0});
for(let i=0;i<155;i++)moving.update();
assert.ok(Math.abs(wrap(moving.rotations.at(-1)-Math.PI/2))<.04,
    "The body must face measured physical displacement");
assert.ok(moving.recorded.at(-1).y>.3,
    "Moving head must still look UP when camera pitch is positive");
assert.ok(Math.abs(wrap(heading(moving.recorded.at(-1))-Math.PI/2))>.2,
    "Moving head yaw must not be reset to travel direction");
moving.camera.pitch=-.4;
for(let i=0;i<90;i++)moving.update();
assert.ok(moving.recorded.at(-1).y<-.3,
    "Moving head must still look DOWN when camera pitch is negative");
moving.setArmed(true);
moving.setMode("first_person");
moving.setAiming(true);
moving.camera.yaw=-2.5;
for(let i=0;i<25;i++)moving.update();
assert.ok(Math.abs(wrap(moving.rotations.at(-1)-Math.PI/2))<.04,
    "ADS camera orbit must not redirect a moving body");
moving.setVelocity({x:0,y:0,z:-3});
for(let i=0;i<155;i++)moving.update();
assert.ok(Math.abs(wrap(moving.rotations.at(-1)-Math.PI))<.05,
    "Moving body yaw must continue to follow physical reversal");
moving.visual.stop();

// A reload interrupts the foot-turn. Body yaw must stay exactly where
// the last planted step left it, regardless of current camera angle.
const interrupt=create(1/60,true);
interrupt.visual.start();
interrupt.setArmed(true);
interrupt.setMode("first_person");
interrupt.setAiming(true);
interrupt.camera.yaw=1.5;
for(let i=0;i<70;i++)interrupt.update();
const interruptedHeading=interrupt.rotations.at(-1);
assert.ok(interruptedHeading>0,"Turn should begin before reload");
interrupt.setReloading(true);
for(let i=0;i<30;i++)interrupt.update();
assert.ok(Math.abs(wrap(interrupt.rotations.at(-1)-interruptedHeading))<1e-8,
    "Reload must freeze turn yaw rather than spin without matching footwork");
interrupt.visual.stop();

const rejected=create(1/60,true);
rejected.setDenyTurns(true);
rejected.visual.start();
rejected.camera.yaw=1.7;
for(let i=0;i<180;i++)rejected.update();
assert.ok(rejected.rotations.every(yaw=>Math.abs(yaw)<1e-8),
    "Rejected native turn must never rotate the unanimated actor");
rejected.visual.stop();

// Live physics ownership must override gait, camera and authored
// foot-turn updates; otherwise the skinned ragdoll fights the YCD actor.
const physical=create(1/60,true);
physical.visual.start();
physical.setRagdoll(true);
const yawCount=physical.rotations.length;
const clipCount=physical.playback.length;
physical.setVelocity({x:3,y:0,z:0});
physical.camera.yaw=2.3;
for(let i=0;i<90;i++)physical.update();
assert.equal(physical.rotations.length,yawCount,
    "Physical ragdoll must not receive scripted body yaw");
assert.equal(physical.playback.length,clipCount,
    "Physical ragdoll must not receive gait or turn YCD");
physical.visual.stop();

console.log("PASS head look 30/60/120Hz; camera-driven four-way gaze while moving; body follows Jolt travel, ADS/reload and ragdoll gates");
