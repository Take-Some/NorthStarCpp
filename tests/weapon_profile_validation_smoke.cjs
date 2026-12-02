// Shared weapon validation preserves initial-equip and live-update contracts.
// Run: node tests/weapon_profile_validation_smoke.cjs
"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const root=path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/weapon");
const calls={spawn:0,destroy:0};
const env={
    Script:class {},
    Contracts:{vector:value=>value},
    WeaponEffects:{},
    Logger:{info(){},warn(){}},
    Factory:{prefab(){
        calls.spawn++;
        return {alive:true,root:{index:7},
            destroy(){this.alive=false;calls.destroy++;}};
    }}
};
const classes=vm.runInNewContext(
    ["profile_validation.js","weapon.js"].map(name=>
        fs.readFileSync(path.join(root,name),"utf8")).join("\n")+
    "\n({Validation:WeaponProfileValidation,Controller:WeaponController});",env);
const {Validation,Controller}=classes;
const base=Object.freeze({
    enabled:true,prefab:"prefabs/weapons/test.nprefab",
    position:Object.freeze({x:0,y:1,z:0}),
    muzzleLocal:Object.freeze({x:0,y:0,z:1}),
    magazineSize:12,initialAmmo:12,reserveAmmo:24,
    roundsPerSecond:6,reloadSeconds:1,range:100,sweepRadius:.02,
    damage:10,minimumDamage:1,accuracyDegrees:2,aimAccuracyDegrees:1
});
const cfg=patch=>({...base,...patch});
const rejects=(mode,patch,message,requiresGrip=false,name="RangeError")=>{
    const value=cfg(patch);
    const invoke=mode==="start"?
        ()=>Validation.validateStart(value,requiresGrip):
        ()=>Validation.validateUpdate(value);
    assert.throws(invoke,{name,message},mode+": "+message);
};

// Shared validation does not mutate or normalize the caller's profile.
const before=JSON.stringify(base);
assert.doesNotThrow(()=>Validation.validateStart(base));
assert.doesNotThrow(()=>Validation.validateUpdate(base));
assert.equal(JSON.stringify(base),before);
assert.doesNotThrow(()=>Validation.validateStart(cfg({
    grip:{bone:"right_hand"},damage:1000000,minimumDamage:1000000,
    accuracyDegrees:20,aimAccuracyDegrees:20,damageFalloffStart:0,
    damageFalloffEnd:100,burstCooldownSeconds:30
}),true));
assert.doesNotThrow(()=>Validation.validateUpdate(cfg({
    magazineSize:10000,initialAmmo:10000,reserveAmmo:Number.MAX_SAFE_INTEGER,
    fireMode:"burst",burstSize:32,burstCooldownSeconds:30,fireGainScale:2
})));

// Initial equip permits omitted ammo and retains its existing magazine range.
// Live updates require an explicit current magazine and enforce their own cap.
assert.doesNotThrow(()=>Validation.validateStart(cfg({initialAmmo:undefined})));
assert.doesNotThrow(()=>Validation.validateStart(cfg({
    magazineSize:10001,initialAmmo:10001
})));
rejects("update",{initialAmmo:undefined},
    "Invalid reconfigured weapon ammunition");
rejects("update",{magazineSize:10001,initialAmmo:10001},
    "Invalid reconfigured weapon ammunition");
rejects("start",{magazineSize:1.5},
    "Weapon magazine, reserve or fireMode invalid");
rejects("update",{reserveAmmo:Number.MAX_SAFE_INTEGER+1},
    "Invalid reconfigured weapon ammunition");
rejects("start",{initialAmmo:13},"Weapon magazine, reserve or fireMode invalid");

// Keep error precedence when several fields are invalid at once.
rejects("start",{magazineSize:0,range:-1},
    "Invalid weapon profile: magazineSize");
rejects("start",{initialAmmo:-1,prefab:""},
    "Weapon magazine, reserve or fireMode invalid");
rejects("start",{prefab:"",damage:-1},
    "Weapon profile requires prefab, muzzleLocal and grip for attached weapons",
    false,"TypeError");
rejects("start",{damage:-1,minimumDamage:-2},
    "Invalid weapon profile: damage");
rejects("start",{minimumDamage:11,reloadCommit:"invalid"},
    "Invalid weapon combat statistics");
rejects("start",{reloadCommit:"invalid",burstCooldownSeconds:31},
    "Invalid reload commit mode");
rejects("start",{fireMode:"burst",burstSize:1,damage:-1},
    "Weapon magazine, reserve or fireMode invalid");
rejects("start",{},"Weapon profile requires prefab, muzzleLocal and "+
    "grip for attached weapons",true,"TypeError");
rejects("update",{roundsPerSecond:0,initialAmmo:-1},
    "Invalid updated weapon stat: roundsPerSecond");
rejects("update",{initialAmmo:-1,damage:-1},
    "Invalid reconfigured weapon ammunition");
rejects("update",{damage:-1,minimumDamage:-2},
    "Invalid reconfigured weapon stat: damage");
rejects("update",{burstCooldownSeconds:-1,fireMode:"burst",burstSize:1},
    "Invalid reconfigured weapon stat: burstCooldownSeconds");
rejects("update",{burstCooldownSeconds:31,reloadCommit:"invalid"},
    "Invalid reconfigured combat statistics");
rejects("update",{reloadCommit:"invalid",fireGainScale:3},
    "Invalid reconfigured reload mode");

for(const value of [-1,NaN,Infinity,31]) {
    rejects("start",{burstCooldownSeconds:value},"Invalid weapon burst cooldown");
}
for(const value of [-1,NaN,Infinity,2.01]) {
    rejects("update",{fireGainScale:value},"Invalid reconfigured fire gain");
}
// Fire gain validation belongs to live reconfiguration in the existing contract.
assert.doesNotThrow(()=>Validation.validateStart(cfg({fireGainScale:NaN})));
rejects("start",{damageFalloffStart:100},"Invalid weapon combat statistics");
rejects("update",{damageFalloffStart:20,damageFalloffEnd:20},
    "Invalid reconfigured combat statistics");
rejects("update",{accuracyDegrees:20.01},"Invalid reconfigured combat statistics");
rejects("start",{aimAccuracyDegrees:2.01},"Invalid weapon combat statistics");

// The controller delegates validation before spawning or changing live ammo.
const invalid=new Controller({profile:()=>cfg({magazineSize:0})});
assert.throws(()=>invalid.start(),{
    name:"RangeError",message:"Invalid weapon profile: magazineSize"
});
assert.equal(calls.spawn,0);
const controller=new Controller({profile:()=>base});
controller.start();
assert.equal(calls.spawn,1);
assert.equal(controller.ammo,12);
assert.throws(()=>controller.reconfigure(cfg({initialAmmo:-1})),{
    name:"RangeError",message:"Invalid reconfigured weapon ammunition"
});
assert.equal(controller.ammo,12,"rejected changes cannot alter ammunition");
assert.equal(controller.reserveAmmo,24);
assert.throws(()=>controller.reconfigure(cfg({
    prefab:"prefabs/weapons/other.nprefab",magazineSize:0
})),{
    name:"Error",message:"Reconfigure cannot replace the equipped prefab/socket"
});
assert.equal(controller.reconfigure(cfg({initialAmmo:5,reserveAmmo:30})),true);
assert.equal(controller.ammo,5);
assert.equal(controller.reserveAmmo,30);
assert.equal(calls.spawn,1,"live stat updates must not respawn the equipped weapon");
controller.stop();
assert.equal(calls.destroy,1);
console.log("Weapon profile validation: PASS (shared rules, boundaries, error order, atomic updates)");
