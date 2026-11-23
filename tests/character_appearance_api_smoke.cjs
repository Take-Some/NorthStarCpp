// Public SDK surface: modular appearance is an engine capability.
const fs=require("node:fs");
const path=require("node:path");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"..");
const script=fs.readFileSync(path.join(root,
    "engine/northstarcpp/resources/sharedAssets/api/character/services.js"),"utf8");
const calls=[];
const model="characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd";
const native={
    equip(index,slot,source,section) {
        calls.push(["equip",index,slot,source,section]);return "characters/_appearance/composite_a.ydd";
    },
    unequip(index,slot) {calls.push(["unequip",index,slot]);return "";},
    slot(index,slot) {calls.push(["slot",index,slot]);return model;},
    reset(index) {calls.push(["reset",index]);return true;}
};
const create=new Function("engine",script+"\nreturn new CharacterService();");
const service=create({character:{appearance:native}});
// Verify the actual public imported Character facade, not only the
// private CharacterService used by the bootstrap.
const sceneScript=fs.readFileSync(path.join(root,
    "engine/northstarcpp/resources/sharedAssets/api/scene/scene.js"),"utf8");
const facadeSource=sceneScript.slice(0,
    sceneScript.indexOf("    // Non-owning authored-entity handle."));
const PublicCharacter=new Function("NorthStar","Events",
    facadeSource+"\nreturn Character;")({character:service},{on(){}});
assert.equal(PublicCharacter.appearance,service.appearance);
assert.deepEqual(PublicCharacter.appearance.slots,
    ["Head","Hair","UpperBody","LowerBody","Footwear","Accessories"]);
assert.equal(service.appearance.equip(7,"Head",model),"characters/_appearance/composite_a.ydd");
assert.equal(service.appearance.slot(7,"Head"),model);
assert.equal(service.appearance.unequip(7,"Head"),"");
assert.equal(service.appearance.reset(7),true);
assert.deepEqual(calls.map(x=>x[0]),["equip","slot","unequip","reset"]);
assert.throws(()=>service.appearance.equip(-1,"Head",model),RangeError);
assert.throws(()=>service.appearance.equip(7,"Arms",model),RangeError);
assert.throws(()=>service.appearance.equip(7,"Head","../foo.ydd"),TypeError);
assert.throws(()=>service.appearance.equip(7,"Head",model,".."),TypeError);
assert.throws(()=>service.appearance.equip(7,"Head","characters/../x.ydd"),TypeError);
console.log("PASS engine.character.appearance SDK: six slots, native delegation, input safety");
