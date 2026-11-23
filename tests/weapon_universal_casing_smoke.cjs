"use strict";
// Universal NorthStar root-SDK casing integration regression.
// Gun-local fallback, authored ports, Jolt body impulses and failure isolation.
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets/api");
const bootstrap=fs.readFileSync(path.join(root,"northstar/bootstrap.js"),"utf8");
const effectsSource=fs.readFileSync(path.join(root,"weapon/effects.js"),"utf8");
assert(bootstrap.replace(/\r\n/g,"\n").includes(effectsSource.replace(/\r\n/g,"\n")),
    "Modular and generated root weapon effects must agree after newline normalization");
let failMaterial=false,failPrefab=false,failImpulse=false,index=40;
const operations=[];
const ctx={engine:{
    logger:{warn:m=>operations.push(["warn",m])},
    weaponfx:{effects:{emitShot:()=>{operations.push(["flash"]);return true;}}},
    physics:{bodies:{
        setBodyMaterial:(id,friction,restitution)=>{
            operations.push(["material",id,friction,restitution]);
            if(failMaterial)throw Error("simulated optional surface provider outage");
            return true;
        },
        applyImpulse:(id,x,y,z)=>{
            operations.push(["impulse",id,x,y,z]);
            if(failImpulse)throw Error("simulated rigid-body outage");
            return null;
        }
    }}
}};
vm.runInNewContext(bootstrap,ctx);
ctx.NorthStar.sceneTypes.registerPrefab(class Prefab {
    static instantiate(uri,options){
        operations.push(["spawn",uri,{...options.position}]);
        if(failPrefab)throw Error("simulated missing casing asset");
        return {root:{index:++index},alive:true};
    }
});
const fx=ctx.NorthStar.modules.engine.WeaponEffects;
const muzzle={x:0,y:.07,z:.24};
const pistol=fx.resolveEjectionLocal({muzzleLocal:muzzle});
assert.equal(Number(pistol.x.toFixed(3)),.025);
assert.equal(Number(pistol.y.toFixed(3)),.085);
assert.equal(Number(pistol.z.toFixed(3)),.125);
const rifle=fx.resolveEjectionLocal({muzzleLocal:muzzle,barrelAxisLocal:{x:1,y:0,z:0}});
assert(Number.isFinite(rifle.x)&&Number.isFinite(rifle.y)&&Number.isFinite(rifle.z));
const authored={x:.011,y:.085,z:.095};
assert.strictEqual(fx.resolveEjectionLocal({muzzleLocal:muzzle,ejectionLocal:authored}),authored);
assert.equal(fx.resolveEjectionLocal({emitCasing:false,muzzleLocal:muzzle}),null);
assert.throws(()=>fx.resolveEjectionLocal({muzzleLocal:muzzle,ejectionLocal:{x:NaN,y:0,z:0}}));
function shot(port){
    return {muzzle:{x:0,y:1.5,z:.24},barrelDirection:{x:0,y:0,z:1},
        casing:{origin:{x:port.x,y:1.5+port.y,z:port.z},
            right:{x:1,y:0,z:0},up:{x:0,y:1,z:0}}};
}
const first=fx.fire({shot:shot(pistol),casingType:"pistol"});
assert(first.casing&&!first.casingFailed);
assert.equal(operations.filter(x=>x[0]==="spawn").length,1);
assert.equal(operations.filter(x=>x[0]==="impulse").length,1);
assert.equal(operations.find(x=>x[0]==="spawn")[1],"prefabs/weapon/pistol_shell.nprefab");
assert.equal(fx.stats().casingsSpawned,1);
operations.length=0;
failMaterial=true;
const second=fx.fire({shot:shot(rifle),casingType:"rifle"});
assert(second.casing&&!second.casingFailed,
    "Optional material failure must not cancel physical ejection");
assert(operations.some(x=>x[0]==="impulse"));
assert.equal(operations.find(x=>x[0]==="spawn")[1],"prefabs/weapon/rifle_shell.nprefab");
assert.equal(fx.stats().casingsSpawned,2);
operations.length=0;
failMaterial=false;failPrefab=true;
const failed=fx.fire({shot:shot(pistol)});
assert.equal(failed.casing,null);
assert(failed.casingFailed);
assert.equal(fx.stats().casingFailures,1);
assert.equal(fx.stats().casingsSpawned,2);
operations.length=0;
failPrefab=false;failImpulse=true;
const rejected=fx.fire({shot:shot(pistol)});
assert(rejected.casingFailed&&rejected.casing===null);
assert.equal(fx.stats().casingFailures,2);
assert.equal(fx.stats().casingsSpawned,2);
operations.length=0;
failImpulse=false;
const skipped=fx.fire({shot:shot(pistol),emitCasing:false});
assert(!skipped.casing&&!skipped.casingFailed);
assert.equal(operations.filter(x=>x[0]==="spawn").length,0);
console.log("PASS universal casing: auto chamber, authored port, pistol/rifle, optional material failure, physics failures, casing-disabled weapons");