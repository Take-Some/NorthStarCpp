"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const events=new Map(),played=[],fx=[],warnings=[],released=[];
let nextId=14;
const holder={alive:true,root:{index:4},snapshot:{position:{x:0,y:1,z:0}}};
const cfg={
    enabled:true,prefab:"prefabs/weapon/pistol.nprefab",
    grip:{bone:"r_hand_prop_attachment"},
    muzzleLocal:{x:0,y:0,z:.2},emitCasing:false,
    magazineSize:6,initialAmmo:2,reserveAmmo:8,
    roundsPerSecond:6,reloadSeconds:.8,range:100,sweepRadius:.03,
    fireMode:"semi",reloadCommit:"notify",
    audio:"audio/weapon/pistol/pistol.nac",
    fireCue:"fire_suppressed",fireGainScale:.4,emitMuzzleFlash:false
};
const env={
    Script:class {},
    Factory:{prefab:()=>({alive:true,root:{index:nextId++},
        destroy(){this.alive=false;}})},
    Player:{index:-1,paused:false,config:{},eye:()=>({x:0,y:1,z:0})},
    Camera:{mode:()=>"third_person"},
    Input:{mouseDown:()=>false,isDown:()=>false},
    NorthStar:{modules:{engine:{Keys:{R:82}}}},
    Contracts:{vector:()=>{},options:x=>x},
    Scene:{get:()=>({position:{x:0,y:1,z:0}}),
        attachToBone:()=>true,detachFromBone:()=>true,
        playAnimation:()=>true,attachmentPoint:(_,p)=>({...p})},
    WeaponBallistics:{solve:()=>({muzzle:{x:0,y:1,z:.2},
        barrelDirection:{x:0,y:0,z:1},direction:{x:0,y:0,z:1},
        hit:null,blocked:false})},
    WeaponEffects:{fire:req=>fx.push(req),
        advanceMotion:()=>{},resetMotion:()=>{},kick:()=>{}},
    Audio:{play:req=>{played.push(req);return 1;}},
    Logger:{warn:x=>warnings.push(x),info:()=>{}},
    Events:{on:(event,handler)=>{
        assert.equal(event,"animation.notify");
        events.set(event,handler);
        return ()=>{events.delete(event);released.push(event);};
    }}
};
const content=["profile_validation.js","weapon.js"].map(name=>
    fs.readFileSync(path.join(__dirname,
        "../engine/northstarcpp/resources/sharedAssets/api/weapon",name),"utf8")
).join("\n");
vm.runInNewContext(content+"\nglobalThis.Controller=WeaponController;",env);
const gun=new env.Controller({profile:()=>cfg,holder:()=>holder});
gun.start();
assert.equal(events.size,1);
assert.equal(gun.fire(),true);
assert.equal(gun.ammo,1);
assert.equal(played.find(x=>x.clip==="fire_suppressed").gain,.4);
assert.equal(fx[0].emitMuzzleFlash,false);
assert.equal(gun.reload(),true);
gun.update(.5);gun.update(.5);
assert.equal(gun.reloading,true,"Timer cannot mint a magazine in notify mode");
assert.equal(gun.ammo,1);
events.get("animation.notify")({entityIndex:999,name:"magazine_inserted"});
assert.equal(gun.ammo,1,"Other weapons cannot commit this reload");
events.get("animation.notify")({entityIndex:gun.weaponIndex,name:"magazine_inserted"});
assert.equal(gun.reloading,false);
assert.equal(gun.ammo,6);
assert.equal(gun.reserveAmmo,3);
assert.equal(gun.notifyAnimation("magazine_inserted"),false,"Duplicate marker ignored");
assert.equal(gun.fire(),true);
assert.equal(gun.ammo,5);
assert.equal(gun.reload(),true);
assert.equal(gun.notifyAnimation("magazine_inserted"),true);
assert.equal(gun.ammo,6,"Notify commits reserve at actual clip frame");
assert.equal(gun.reserveAmmo,2);
assert.equal(gun.reloading,true,"Animation can complete after magazine inserted");
gun.update(.5);gun.update(.5);
assert.equal(gun.reloading,false);
assert.equal(gun.fire(),true);
assert.equal(gun.ammo,5);
assert.equal(gun.reload(),true);
for(let i=0;i<8;++i)gun.update(.5);
assert.equal(gun.reloading,false,"Missing notify fails closed and stops waiting");
assert.equal(gun.ammo,5,"Timeout cannot silently replenish ammo");
assert.equal(gun.reserveAmmo,2);
assert.ok(warnings.some(x=>x.includes("Reload notify timeout")));
gun.stop();
assert.equal(events.size,0);
assert.deepEqual(released,["animation.notify"]);
console.log("PASS reload notify + suppressor NAC/fire flash + fallback timeout");
