"use strict";
// Regression for root WeaponController -> WeaponBallistics -> WeaponEffects.
// Every fired round spawns one real casing without game-specific scripts.
const vm=require("node:vm"),fs=require("node:fs"),path=require("node:path");
const assert=require("node:assert/strict");
const sdk=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets/api/weapon");
const read=n=>fs.readFileSync(path.join(sdk,n),"utf8");
const calls=[];
let next=20;
const ctx={
    Script:class {},WeaponRecoilMotion:class { reset(){} trigger(){} advance(){} sample(){return {}; } },
    Player:{index:-1,entityId:"",paused:false},
    Camera:{mode:()=>"third_person"},
    Input:{mouseDown:()=>false},
    Contracts:{vector:()=>{},options:v=>v},
    Logger:{warn:message=>calls.push(["warn",message]),info:()=>{}},
    Audio:{play:()=>0},
    Particles:{tryEmit:()=>true},
    Physics:{
        applyImpulse:(index,v)=>calls.push(["impulse",index,v]),
        setBodyMaterial:()=>true
    },
    Factory:{prefab:(uri,options)=>{
        calls.push(["prefab",uri,options]);
        return {alive:true,root:{index:++next},destroy(){this.alive=false;}};
    }},
    WeaponBallistics:{solve:args=>{
        calls.push(["solve",args]);
        const port=args.ejectionLocal;
        return {muzzle:{x:0,y:1.65,z:0},
            barrelDirection:{x:0,y:0,z:1},
            casing:port?{origin:{x:port.x,y:1.65+port.y,z:port.z},
                right:{x:1,y:0,z:0},up:{x:0,y:1,z:0}}:null,
            blocked:false,hit:null};
    }},
    Scene:{get:()=>null},
};
vm.runInNewContext(read("effects.js")+"\n"+read("profile_validation.js")+"\n"+read("weapon.js")+
    "\nglobalThis.Controller=WeaponController;globalThis.Effects=WeaponEffects;",ctx);
const defaultProfile={
    enabled:true,prefab:"prefabs/weapon/pistol.nprefab",
    position:{x:0,y:1,z:0},
    muzzleLocal:{x:0,y:.07,z:.24},
    magazineSize:5,reserveAmmo:20,roundsPerSecond:5,
    reloadSeconds:1.0,range:100,sweepRadius:.05,
    casingAudio:null,cameraRecoil:false
};
function fire(profile){
    const c=new ctx.Controller({profile:()=>profile,playerDriven:false});
    c.start();
    const initial=c.ammo;
    assert.equal(c.fire(),true);
    assert.equal(c.ammo,initial-1);
    c.stop();
}
fire({...defaultProfile});
assert.equal(calls.filter(c=>c[0]==="impulse").length,1);
let solve=calls.find(c=>c[0]==="solve")[1];
assert(solve.ejectionLocal&&Math.abs(solve.ejectionLocal.x-.025)<.001,
    "A gun lacking ejectionLocal must still eject a casing");
assert(calls.some(c=>c[0]==="prefab"&&c[1]==="prefabs/weapon/pistol_shell.nprefab"));
calls.length=0;
const explicit={x:.011,y:.085,z:.095};
fire({...defaultProfile,casingType:"rifle",ejectionLocal:explicit});
solve=calls.find(c=>c[0]==="solve")[1];
assert.equal(solve.ejectionLocal,explicit);
assert(calls.some(c=>c[0]==="prefab"&&c[1]==="prefabs/weapon/rifle_shell.nprefab"));
assert.equal(calls.filter(c=>c[0]==="impulse").length,1);
calls.length=0;
fire({...defaultProfile,emitCasing:false});
assert.equal(calls.filter(c=>c[0]==="impulse").length,0);
assert.equal(calls.filter(c=>c[0]==="prefab"&&c[1].includes("_shell.")).length,0);
assert.equal(ctx.Effects.stats().casingsSpawned,2);
console.log("PASS universal controller: unconfigured pistol, explicit rifle, non-ejecting weapon; exactly one casing per shot");