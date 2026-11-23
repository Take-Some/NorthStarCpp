"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const src=fs.readFileSync(path.join(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api/vfx/vfx.js"),"utf8");
const calls=[];
let decalId=13,fireId=41;
const env={
    EngineCapabilityError:class extends Error{},
    Contracts:{
        vector(v,label) {
            if(!v||![v.x,v.y,v.z].every(Number.isFinite))
                throw new TypeError("Invalid "+label);
        },
        number(v,label,min,max) {
            if(!Number.isFinite(v)||v<min||v>max)
                throw new RangeError(label);
        }
    },
    engine:{vfx:{
        explosions:{emit:(...x)=>{calls.push(["explode",...x]);return true;}},
        fire:{
            start:(...x)=>{calls.push(["fire",...x]);return fireId++;},
            stop:id=>{calls.push(["stopFire",id]);return true;}
        },
        weather:{
            configure:(...x)=>{calls.push(["weather",...x]);return true;},
            state:()=>({type:"rain",intensity:.75})
        },
        decals:{
            add:(...x)=>{calls.push(["decal",...x]);return decalId++;},
            remove:id=>{calls.push(["removeDecal",id]);return true;}
        },
        particles:{stats:()=>({backend:"cpu-swept-physics",particles:64,decals:1,collisions:4})}
    }}
};
vm.runInNewContext(src+"\nglobalThis.VFX=VFX;",env,{
    filename:"engine_vfx_runtime_smoke.js"
});
const {VFX}=env;
const position={x:1,y:2,z:3};
const normal={x:0,y:1,z:0};
assert(VFX.explosions.emit({position,radius:2,intensity:1.5}));
assert.equal(VFX.fire.start({position,radius:.8,lifetime:10}),41);
assert(VFX.fire.stop(41));
assert(VFX.weather.configure({type:"rain",intensity:.7}));
assert.equal(VFX.weather.state().type,"rain");
const decal=VFX.decals.add({position,normal,width:.1,height:.1,
    lifetime:60,materialId:3});
assert.equal(decal,13);
assert(VFX.decals.remove(decal));
assert.equal(VFX.particles.stats().backend,"cpu-swept-physics");
assert.equal(VFX.particles.stats().collisions,4);
assert.throws(()=>VFX.decals.add({position,normal:{x:0,y:0,z:Infinity}}),
    /Invalid/);
assert.throws(()=>VFX.weather.configure({type:"tornado",intensity:1}),
    /Unknown/);
assert.throws(()=>VFX.fire.start({position,lifetime:-1}),
    /Fire lifetime/);
assert.equal(calls.map(x=>x[0]).join(","),
    "explode,fire,stopFire,weather,decal,removeDecal");
delete env.engine.vfx.explosions.emit;
assert.throws(()=>VFX.explosions.emit({position}),/vfx.explosions/);
console.log("PASS Engine.VFX typed facade: explosion/fire/weather/decal/provider loss");
