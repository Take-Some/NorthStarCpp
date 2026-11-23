"use strict";
const assert=require("node:assert/strict"),fs=require("node:fs"),
      path=require("node:path"),vm=require("node:vm");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const read=p=>fs.readFileSync(path.join(root,...p.split("/")),"utf8");
const sandbox={
  engine:{
    assets:{animations:{readManifest:read}},
    scene:{prefabs:{read(p){
      const line=read(p).split("\n").find(s=>s.startsWith("entity 1 0 "));
      const model=line?.match(/"([^"]+\.ydd)"/);
      assert(model);
      return {objects:[{parent:"0",asset:model[1]}]};
    }}}
  },
  Scene:{findByName:()=>null},EngineCapabilityError:Error
};
sandbox.NorthStar={sceneTypes:{Prefab:{readDescriptor:sandbox.engine.scene.prefabs.read}}};
vm.createContext(sandbox);
vm.runInContext(read("api/core/contracts.js")+read("api/character/services.js")+
  read("api/assets/assets.js")+"\nthis.Service=PlayerService;",sandbox);
const service=new sandbox.Service();
const prefab="prefabs/characters/female_urban_01.nprefab";
const initial=service.configure({
  enabled:true,character:{prefab,renderedByProject:true,entityName:"SkeletalMesh"},
  camera:{initialMode:"third_person"},movement:{jumpKey:32},
  weapon:{enabled:false}
});
assert(initial.character.animationReady);
assert.equal(initial.character.resources.animations.length,12);
for(const key of ["idle","walking","running","sprinting","jumping","falling","landingSoft","landingMedium","landingHard"]) {
  const mapping=initial.character.states[key];
  assert(mapping, "missing state "+key);
  assert(initial.character.resources.animations.some(a=>a.name===mapping),
         "unbound native YCD animation "+key+"="+mapping);
}

assert.equal(initial.character.resources.model,
  "characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd");
assert.equal(initial.character.resources.skeleton,
  "characters/humanoid/skeletons/female_base.ymt");
assert.strictEqual(service.switchCharacter(prefab),initial.character);
assert.equal(service.config.camera,initial.camera);
assert.equal(service.config.movement,initial.movement);
assert.equal(service.config.weapon,initial.weapon);
const previous=service.config;
assert.throws(()=>service.switchCharacter("prefabs/characters/unknown.nprefab"));
assert.throws(()=>service.switchCharacter("prefabs/characters/abby.nprefab"));
assert.strictEqual(service.config,previous);
console.log("PASS CharacterSwitchLab native female preset, idempotence, and obsolete prefab rejection");
