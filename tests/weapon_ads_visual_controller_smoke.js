// Regression: a Factory.weapon controller must activate FPS ADS even
// when it is independent of the persistent Player.inventory.weapons registry.
// Runs the actual modular weapon/character SDK classes in a bounded VM.
"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const api=path.join(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const sceneModes=[];
const weaponAttachments=[];
const graphs=[],graphParameters=[];
const avatar={
    alive:true,index:7,
    setRotation() {},
    setPosition() {}
};
const pawn={id:1,position:{x:0,y:0,z:0}};
const inventory={weapons:{equipped:null}};
let aiming=true;
let cameraMode="first_person";
const context={
    Script:class Script {},
    Player:{
        enabled:true,index:0,entityId:1,paused:false,
        inventory,config:{
            character:{
                prefab:"prefabs/characters/abby.nprefab",
                entityName:"SkeletalMesh",
                firstPersonViewmodel:{forward:0.52,drop:0.115,right:0.063,armPitch:0},
                resources:{locomotionGraph:"characters/abby/animations/locomotion_2d.nagraph.xml",
                    animations:[{name:"idle",source:"idle.ycd",clip:"idle"}]}
            },
            weapon:{
                enabled:true,displayName:"Pistol",
                prefab:"prefabs/weapon/pistol.nprefab",
                position:{x:0,y:1,z:0},
                muzzleLocal:{x:0,y:0,z:0.2},
                magazineSize:12,reserveAmmo:72,roundsPerSecond:5,
                reloadSeconds:1.8,range:110,sweepRadius:0.055,
                emitCasing:false,
                grip:{bone:"r_hand_prop_attachment",originalSourcePose:true,aimDownSights:{
                forward:0.52,drop:0.115,right:0.063,armPitch:0
            }}}
        },
        motionState:()=>({grounded:true})
    },
    Factory:{
        prefab:()=>({
            root:{index:11},
            alive:true,
            destroy(){this.alive=false;}
        })
    },
    Scene:{
        findPawn:()=>pawn,
        get:()=>({position:{x:0,y:1.30,z:0}}),
        findByName:name=>name==="SkeletalMesh"?{parent:1}:null,
        handleByName:name=>name==="SkeletalMesh"?avatar:null,
        setVisualMode:(id,mode,options)=>sceneModes.push({id,mode,options}),
        playAnimation() {},
        setAnimationGraph:(id,ref)=>graphs.push({id,ref}),
        setAnimationGraphParameter:(id,name,value)=>graphParameters.push({id,name,value}),
        attachToBone(...args){weaponAttachments.push(args);},
        detachFromBone(){}
    },
    Physics:{ragdollState:()=>({active:false,requested:false})},
    Camera:{mode:()=>cameraMode,angles:()=>({yaw:0,pitch:0})},
    Input:{mouseDown:(button)=>button===1&&aiming,isDown:()=>false},
    NorthStar:{modules:{engine:{Keys:{R:82}}}},
    Contracts:{vector(v){assert.equal(typeof v.x,"number");}},
    Logger:{info(){},warn(){}},
    WeaponEffects:{viewMotion:()=>({backMeters:0,armImpulse:0}),resetMotion(){},advanceMotion(){}},
    Events:{scope:()=>({on(){},dispose(){}})}
};
vm.createContext(context);
for(const [file,globalName,className] of [
    ["weapon/weapon.js","TestWeaponController","WeaponController"],
    ["character/endorphin.js","TestEndorphin","Endorphin"],
    ["character/locomotion_direction.js","TestLocomotionDirectionSelector","LocomotionDirectionSelector"],
    ["character/player_visual.js","TestPlayerCharacterVisual","PlayerCharacterVisual"]
]){
    const source=fs.readFileSync(path.join(api,file),"utf8");
    vm.runInContext(source+"\nthis."+globalName+"="+className+";",context,{filename:file});
}
// Use the REAL AbbyPistolDemo weapon asset profile (not a synthetic
// description that can silently disagree with a camera/skeleton change).
const projectProfile={};
const projectSource=fs.readFileSync(path.join(__dirname,
    "../../Projects/AbbyPistolDemo/assets/scripts/playerConfig.js"),"utf8")
    .replace(/import\s+\{\s*Player,\s*Keys,\s*Assets\s*\}\s+from\s+["']@northstar\/engine["'];/,
             "const {Player,Keys,Assets}=__sdk;");
vm.runInNewContext(projectSource,{
    __sdk:{
        Player:{configure:value=>{projectProfile.config=value;}},
        Keys:{Escape:27,F10:121},
        Assets:{weaponAnimations:()=>({dictionary:"animations/weapon/pistol/military-pistol.ycd",idle:"idle"})}
    }
},{filename:"AbbyPistolDemo/playerConfig.js"});
assert.ok(projectProfile.config?.weapon?.attachment,
    "Project weapon must declare a socket and ADS presentation");
context.Player.config.weapon=projectProfile.config.weapon;
const WeaponController=context.TestWeaponController;
const PlayerCharacterVisual=context.TestPlayerCharacterVisual;
const visual=new PlayerCharacterVisual();
visual.update(0.016);
assert.ok(graphs.some(x=>x.id===avatar.index && x.ref.endsWith(".nagraph.xml")),
    "Native Blend2D graph was not activated for an opted-in actor");
assert.ok(graphParameters.some(x=>x.name==="localX") &&
          graphParameters.some(x=>x.name==="localZ"),
    "Blend2D axis values did not reach the Scene animation API");
assert.equal(sceneModes.at(-1).options.ads,undefined,
    "Before equipping, no ADS viewmodel is expected");
const controller=new WeaponController({holder:()=>avatar});
controller.start();
assert.equal(weaponAttachments.at(-1)?.at(-1),"camera_forward",
    "Original source pistol ADS must stay camera aligned");
// Actual source-backed female character: ADS and socket must not share
// one RY180 correction. Validate the shipped project metadata, not a mock.
const pistoI=context.Player.config.weapon;
assert.equal(pistoI.presentation.forwardAxis,"+Z");
assert.equal(pistoI.presentation.upAxis,"+Y");
assert.equal(pistoI.attachment.socket,"WeaponRight");
assert.equal(pistoI.attachment.rotationOffsetDegrees.y,180);
assert.equal(pistoI.attachment.adsRotationOffsetDegrees.y,0);
assert.equal(weaponAttachments.at(-1)[2],"WeaponRight");
assert.equal(weaponAttachments.at(-1)[4].y,0,
    "ADS must not inherit animated socket RY180");
assert.equal(JSON.stringify(pistoI.sockets.muzzle.position),
             JSON.stringify(pistoI.muzzleLocal),
             "Ballistic and render muzzle points must agree");
assert.ok(pistoI.sockets.frontSight.position.z>
          pistoI.sockets.rearSight.position.z);
assert.equal(WeaponController.activePlayer,controller,
    "Factory.weapon active controller must be exposed to visual script");
assert.equal(inventory.weapons.equipped,null,
    "This test must not implicitly register a WeaponInventory entry");
visual.update(.016);
assert.equal(sceneModes.at(-1).mode,"first_person_body");
assert.equal(sceneModes.at(-1).options.ads,true,
    "The real equipped Factory weapon must activate ADS without inventory");
aiming=false;
controller.update(.016);
assert.equal(weaponAttachments.at(-1)?.at(-1),"socket",
    "Source-keyed pistol hip-fire must follow WeaponRight");
assert.equal(weaponAttachments.at(-1)[4].y,180,
    "Socket-mode pistol must correct the flipped original RED4 weapon basis");
visual.update(.016);
assert.equal(sceneModes.at(-1).options.ads,undefined,
    "Releasing ADS must return to the regular presentation");
aiming=true;
controller.update(.016);
assert.equal(weaponAttachments.at(-1)?.at(-1),"camera_forward",
    "ADS return must restore camera-aligned aiming attachment");
assert.equal(weaponAttachments.at(-1)[4].y,0,
    "Repeated ADS transitions must not accumulate basis corrections");
cameraMode="third_person";
controller.update(.016);
assert.equal(weaponAttachments.at(-1)?.at(-1),"socket");
assert.equal(weaponAttachments.at(-1)[4].y,180,
    "Third-person socket must use the same weapon basis as FPS hip-fire");
cameraMode="first_person";
controller.update(.016);
assert.equal(weaponAttachments.at(-1)?.at(-1),"camera_forward");
assert.equal(weaponAttachments.at(-1)[4].y,0);
visual.update(.016);
assert.equal(sceneModes.at(-1).options.ads,true,
    "ADS must work again across repeated transitions");
controller.stop();
assert.equal(WeaponController.activePlayer,null);
visual.update(.016);
assert.equal(sceneModes.at(-1).options.ads,undefined,
    "Weapon disposal must disable the armed ADS presentation");
visual.stop();
console.log("PASS Factory.weapon / PlayerCharacterVisual ADS lifecycle");
