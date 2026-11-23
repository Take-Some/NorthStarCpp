// Node smoke: actual authored VFS XML -> modular SDK character/weapon loader.
"use strict";
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const root=path.resolve(__dirname,"../engine/northstarcpp/resources/sharedAssets");
const source=[
    fs.readFileSync(path.join(root,"api/core/contracts.js"),"utf8"),
    fs.readFileSync(path.join(root,"api/character/services.js"),"utf8"),
    fs.readFileSync(path.join(root,"api/assets/assets.js"),"utf8")
].join("\n");
function sdk(override=null) {
    const engine={assets:{animations:{readManifest(p) {
        assert.match(p,/^(characters|animations)\//);
        return override?.(p)??fs.readFileSync(path.join(root,p),"utf8");
    }}}};
    return new Function("engine",source+"\nreturn {"+
        "CharacterPrefabProfile,AnimationCatalog,CharacterService,PlayerService,Assets};")(engine);
}
function run() {
    const {CharacterPrefabProfile,AnimationCatalog,CharacterService,PlayerService,Assets}=sdk();
    const abby=CharacterPrefabProfile.load("prefabs/characters/abby.nprefab");
    assert.equal(abby.characterId,"abby");
    assert.equal(abby.resourceOwner,"abby");
    assert.equal(abby.resources.model,"characters/abby/models/abby.ydd");
    assert.equal(abby.resources.skeleton,"characters/abby/models/abby.ymt");
    assert.equal(abby.animationReady,true);
    assert(abby.resources.animations.length>=17);
    assert.equal(abby.states.weaponReload,"reload_pistol");
    assert.equal(abby.tuning.walkToRun,2.215);
    assert.equal(abby.tuning.runToSprint,3.695);
    assert.equal(abby.tuning.walkSpeed,.2);
    assert.equal(abby.tuning.gaitHysteresis,.18);
    assert.equal(abby.tuning.headingSeconds,.12);
    const names=new Set(abby.resources.animations.map(a=>a.name));
    assert(names.has("obstacle_brace"));
    const turnClips=abby.resources.animations.filter(entry=>entry.turn);
    assert.deepEqual(turnClips.map(entry=>entry.turn.degrees).sort((a,b)=>a-b),
        [-180,-135,-90,-45,45,90,135,180]);
    assert(turnClips.every(entry=>Object.isFrozen(entry.turn) &&
        entry.turn.begin<entry.turn.end && entry.turn.end<entry.turn.finish));
    for(const clip of Object.values(abby.states))assert(names.has(clip));
    for(const id of ["ellie","isaac"]) {
        const profile=CharacterPrefabProfile.load(
            "prefabs/characters/"+id+".nprefab");
        assert.equal(profile.characterId,id);
        assert.equal(profile.animationReady,
            profile.resources.animations.length>0);
        // Some characters currently expose retargeted fallback YCDs while
        // their original ICE clips are still non-playable native metadata.
        for(const entry of profile.resources.animations)
            assert.match(entry.source,/\.ycd$/);
    }
    // Deprecated preview variants are only registered if a live prefab
    // exists. No orphan profile is treated as a playable character.
    if(fs.existsSync(path.join(root,
        "prefabs/characters/ellie_preview.nprefab"))) {
        const preview=CharacterPrefabProfile.load(
            "prefabs/characters/ellie_preview.nprefab");
        assert.equal(preview.resourceOwner,"ellie");
        assert.equal(preview.resources.model,
            "characters/ellie/models/ellie_preview.ydd");
    }
    const weapon=Assets.weaponAnimations("pistol");
    assert.deepEqual({...weapon},{
        dictionary:"animations/weapon/pistol/military-pistol.ycd",
        idle:"idle",fire:"p-fire",reload:"p-reload",
        empty:"p-semiauto-empty"
    });
    assert(Object.isFrozen(weapon));
    assert.strictEqual(Assets.weaponAnimations("pistol"),weapon,
        "Repeated weapon lookups must reuse an immutable descriptor");
    assert.throws(()=>Assets.weaponAnimations("../pistol"),TypeError);
    assert.throws(()=>CharacterPrefabProfile.load(
        "prefabs/characters/../abby.nprefab"),TypeError);
    assert.throws(()=>AnimationCatalog.load(
        "animations/weapon/../weapon/pistol/animations.xml"),TypeError);
    const player=new PlayerService();
    const configured=player.configure({enabled:true,character:{
        prefab:"prefabs/characters/abby.nprefab",tuning:{headingSeconds:.21}
    }});
    assert.equal(configured.character.animationReady,true);
    assert.equal(configured.character.tuning.headingSeconds,.21);
    assert.equal(configured.character.tuning.walkToRun,2.215);
    assert.equal(configured.character.resources.animations.length,
        abby.resources.animations.length);
    const characters=new CharacterService();
    class Controller {constructor(options){this.options=options;}}
    characters.registerController(Controller);
    const instance=characters.createController({
        prefab:"prefabs/characters/abby.nprefab",tuning:{walkSpeed:.4}});
    assert.equal(instance.options.tuning.walkSpeed,.4);
    assert.equal(instance.options.tuning.runToSprint,3.695);
    const brokenTurn=sdk(p=>p==="characters/abby/animations/animations.xml"?
        fs.readFileSync(path.join(root,p),"utf8").replace('turnDegrees="-45"','turnDegrees="0"'):null);
    assert.throws(()=>brokenTurn.AnimationCatalog.load(
        "characters/abby/animations/animations.xml"),/Invalid turn animation timing/);
    const broken=sdk(p=>p==="characters/abby/character.xml"?
        fs.readFileSync(path.join(root,p),"utf8").replace(
            'idle="idle"','idle="missing_state"'):null);
    const brokenProfile=broken.CharacterPrefabProfile.load(
        "prefabs/characters/abby.nprefab");
    assert.equal(brokenProfile.animationReady,false);
    assert.deepEqual([...brokenProfile.missingAnimations],["missing_state"]);
    assert.throws(()=>new broken.PlayerService().configure({
        enabled:true,character:{prefab:"prefabs/characters/abby.nprefab"}
    }),/missing_state/);
    console.log("PASS: active prefabs, 3 character profiles, shared weapon catalog, "+
        "locomotion, overrides, security and state validation");
}
run();
