"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const source=fs.readFileSync(path.join(__dirname,"..","engine","northstarcpp",
    "resources","sharedAssets","api","ui","materials.js"),"utf8");
const ShaderMaterials=vm.runInNewContext(source+"\nUIShaderMaterials;");
const events=new Map(),applied=[];
const root={
    has:id=>id==="htmlPanel",
    onChange(id,fn){events.set(id,fn);return this;},
    off(id,name,fn){assert.equal(name,"change");assert.equal(events.get(id),fn);events.delete(id);return this;},
    set(id,props){assert.equal(id,"htmlPanel");applied.push(props);return this;}
};
assert.throws(()=>ShaderMaterials.bind(root,"invalid",[]),/valid UI root/);
assert.throws(()=>ShaderMaterials.bind(root,"htmlPanel",[{id:".."}]),/selector/);
const controller=ShaderMaterials.bind(root,"htmlPanel",[
    {id:"panel",effect:"scan",strength:0.32},
    {id:"primary",effect:"glow",strength:0.91,tint:"#22AAFF"}
]);
assert.equal(controller.count,0);
events.get("htmlPanel")({value:JSON.stringify({
    ns_material_layout:1,regions:[
        ["panel",0.18,0.14,0.7,0.68],
        ["primary",0.5,0.36,0.12,0.12]
    ]
})});
assert.equal(controller.count,2);
let latest=JSON.parse(applied.at(-1).ui_shader_materials);
assert.equal(latest.version,1);
assert.equal(latest.regions.length,2);
assert.equal(latest.regions[1].effect,1);
assert.deepEqual([...latest.regions[1].rect],[0.5,0.36,0.12,0.12]);
const before=applied.length;
controller.set("primary",{strength:0.35,tint:"#FFAA33"});
assert.equal(applied.length,before+1);
latest=JSON.parse(applied.at(-1).ui_shader_materials);
assert.equal(latest.regions[1].strength,0.35);
assert.equal(latest.regions[1].tint[0],1);
assert.throws(()=>controller.set("primary",{strength:4}),/Invalid UI material/);
assert.equal(JSON.parse(applied.at(-1).ui_shader_materials).regions[1].strength,0.35);
const after=applied.length;
events.get("htmlPanel")({value:JSON.stringify({ns_material_layout:1,regions:[
    ["panel",0.18,0.14,0.7,0.68],["primary",0.5,0.36,0.12,0.12]
]})});
assert.equal(applied.length,after,"Same DOM geometry must not republish uniforms");
events.get("htmlPanel")({value:JSON.stringify({
    ns_material_layout:1,regions:[["panel",0.18,0.14,0.7,0.68]]
})});
assert.equal(controller.count,1);
controller.dispose();
assert.equal(events.size,0);
assert.deepEqual(JSON.parse(applied.at(-1).ui_shader_materials).regions,[]);
console.log("PASS engine.ui GPU shader material bound uniforms, geometry changes, validation and disposal");
