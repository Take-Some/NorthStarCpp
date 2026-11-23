"use strict";
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const engine={assets:{animations:{readManifest(name){
    if(!/^(characters|animations)\//.test(name) || name.includes(".."))
        throw Error("Invalid VFS path");
    return fs.readFileSync(path.join(root,...name.split("/")),"utf8");
}}}};
const sandbox={engine,EngineCapabilityError:Error};
const js=fs.readFileSync(path.join(root,"api/core/contracts.js"),"utf8")+
    fs.readFileSync(path.join(root,"api/character/services.js"),"utf8")+
    fs.readFileSync(path.join(root,"api/assets/assets.js"),"utf8");
vm.runInNewContext(js+"\nthis.Profile=CharacterPrefabProfile;this.Player=PlayerService;this.AssetsTest=Assets;",sandbox);
assert.equal(typeof sandbox.AssetsTest.nativeAnimationSources,"undefined");
const required=["idle","walk","run","sprint","jump","fall",
    "land_soft","land_medium","land_hard","crouch_idle","obstacle_brace"];
for(const id of ["ellie","isaac"]) {
    const prefab="prefabs/characters/"+id+".nprefab";
    const profile=sandbox.AssetsTest.characterPrefab(prefab);
    assert.equal(profile.resources.model,"characters/"+id+"/models/"+id+".ydd");
    assert.equal(profile.resources.animations.length,17);
    assert.equal(profile.animationReady,true);
    assert.equal(profile.missingAnimations.length,0);
    const refs=profile.resources.animations;
    assert.equal(new Set(refs.map(x=>x.name)).size,17);
    for(const name of required){
        const entry=refs.find(x=>x.name===name);
        assert(entry, id+" missing "+name);
        assert.equal(entry.source,"characters/"+id+"/animations/"+name+".ycd");
        assert.equal(entry.clip,name);
        assert(fs.existsSync(path.join(root,...entry.source.split("/"))));
    }
    const player=new sandbox.Player().configure({
        enabled:true,character:{prefab}});
    assert.equal(player.character.resources.model,profile.resources.model);
    assert.equal(player.character.resources.skeleton,
        "characters/"+id+"/models/"+id+".ymt");
    assert.equal(player.character.resources.animations.length,17);
    assert.equal(player.character.states.walking,"walk");
    assert.equal(player.character.states.landingHard,"land_hard");
    assert(!Object.prototype.hasOwnProperty.call(player.character.resources,
        "nativeSourceIndex"));
    console.log("PASS",id,"17 native authored YCD animations, player prefab binding");
}
