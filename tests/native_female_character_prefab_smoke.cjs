"use strict";
const assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const read=p=>fs.readFileSync(path.join(root,...p.split("/")),"utf8");
const sandbox={
 engine:{assets:{animations:{readManifest:read}},
 scene:{prefabs:{read(p){
 const line=read(p).split("\n").find(s=>s.startsWith("entity 1 0 "));
 const model=line.match(/"([^"]+\.ydd)"/)[1];
 return {objects:[{parent:"0",asset:model}]};
 }}}},
 Scene:{findByName:()=>null},EngineCapabilityError:Error
};
sandbox.NorthStar={sceneTypes:{Prefab:{readDescriptor:sandbox.engine.scene.prefabs.read}}};
vm.createContext(sandbox);
vm.runInContext(read("api/core/contracts.js")+read("api/character/services.js")+read("api/assets/assets.js")+"\nthis.Service=PlayerService;",sandbox);
const service=new sandbox.Service(),prefab="prefabs/characters/female_urban_01.nprefab";
const char=service.configure({enabled:true,character:{prefab,renderedByProject:true,entityName:"SkeletalMesh"},camera:{initialMode:"third_person"},movement:{jumpKey:32},weapon:{enabled:false}}).character;
assert.equal(char.characterId,"female_urban_01");
assert.equal(char.resourceOwner,"humanoid");
assert.equal(char.animationReady,true);
assert.equal(char.presentation.forwardAxis,"-Z");
assert.equal(char.presentation.yawSign,-1);
assert.equal(char.presentation.yawOffsetDegrees,180);
assert.equal(char.resources.animations.length,12);
for(const key of ["idle","walking","running","sprinting","jumping","falling","landingSoft","landingMedium","landingHard"]) {
  const mapping=char.states[key];
  assert(mapping, "missing state "+key);
  assert(char.resources.animations.some(a=>a.name===mapping),
         "unbound native YCD animation "+key+"="+mapping);
}

assert.equal(char.resources.model,"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd");
assert.equal(char.resources.skeleton,"characters/humanoid/skeletons/female_base.ymt");
const again=service.switchCharacter(prefab);
assert.equal(again.prefab,prefab);
assert.strictEqual(again,service.switchCharacter(prefab));
assert.throws(()=>service.switchCharacter("prefabs/characters/abby.nprefab"));
console.log("PASS native female prefab profile, animation catalog, shared humanoid skeleton, and obsolete Abby rejection");
