// Character and shared animation catalogs through the same V8 services used by Player.
"use strict";
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const source=fs.readFileSync(path.join(root,"api/character/services.js"),"utf8");
let readCount=0;
const engine={assets:{animations:{readManifest(asset){
    readCount++;
    if(!/^(characters\/|animations\/)/.test(asset))throw Error("unsafe VFS path");
    return fs.readFileSync(path.join(root,...asset.split("/")),"utf8");
}}}};
const sandbox={engine,Assets:{readAnimationManifest:asset=>engine.assets.animations.readManifest(asset)},EngineCapabilityError:Error};
vm.runInNewContext(source+"\nthis.Catalog=AnimationCatalog;this.PlayerServiceTest=PlayerService;this.CharacterPrefabProfileTest=CharacterPrefabProfile;",sandbox);
const animations=sandbox.Catalog.load("characters/abby/animations/animations.xml");
const byName=new Map(animations.map(x=>[x.name,x]));
assert.equal(byName.get("walk").source,"characters/abby/animations/mm-explore.ycd");
assert.equal(byName.get("reload_pistol").source,"animations/weapon/pistol/military-pistol.ycd");
assert.equal(byName.get("reload_pistol").clip,"p-reload");
assert.equal(byName.get("idle").clip,"abby-mm-explore-idle");
assert(animations.length>=17,"Abby must include the verified locomotion/action clips");
const profile=sandbox.CharacterPrefabProfileTest.load(
    "prefabs/characters/abby.nprefab");
assert.equal(profile.resources.model,"characters/abby/models/abby.ydd");
assert.equal(profile.resources.animations.length,animations.length);
assert.equal(profile.states.weaponReload,"reload_pistol");
assert.equal(profile.locomotion.walkSpeed,1.48);
const prefabPlayer=new sandbox.PlayerServiceTest();
const prefabConfig=prefabPlayer.configure({enabled:true,character:{
    prefab:"prefabs/characters/abby.nprefab",renderedByProject:true}});
assert.equal(prefabConfig.character.resources.animations.length,animations.length);
assert.equal(prefabConfig.character.states.weaponReload,"reload_pistol");
assert.equal(prefabConfig.character.locomotion.runSpeed,2.95);
assert.throws(()=>sandbox.CharacterPrefabProfileTest.load(
    "prefabs/characters/../abby.nprefab"),/Character prefab/);
const reads=readCount;
sandbox.Catalog.load("characters/abby/animations/animations.xml");
assert.equal(readCount,reads,"catalog should be cached");
const player=new sandbox.PlayerServiceTest();
const config=player.configure({enabled:true,character:{resources:{
    animationLibrary:"characters/abby/animations/animations.xml",
    animations:[{name:"idle",source:"custom/idle.ycd",clip:"override"}]}}});
assert.equal(config.character.resources.animations.find(x=>x.name==="idle").clip,"override");
assert(Object.isFrozen(config.character.resources.animations));
assert.throws(()=>sandbox.Catalog.load("../outside.xml"),/Invalid animation catalog/);
assert.throws(()=>sandbox.Catalog.load("characters/abby/animations/../../unsafe.xml"),/Invalid animation catalog/);
assert.throws(()=>sandbox.Catalog.load("characters/abby/animations/animations.txt"),/Invalid animation catalog/);
console.log("PASS: XML manifests, shared include, character override, caching, VFS validation");
