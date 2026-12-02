"use strict";
// Engine.Weapon: two authored definitions, one physical controller at a time.
// The C++ providers still own collision, audio, scene and particle effects.
const assert=require("node:assert/strict");
const fs=require("node:fs");
const path=require("node:path");
const vm=require("node:vm");
const root=path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api");
const src=name=>fs.readFileSync(path.join(root,name),"utf8");
const spawns=[],shots=[],equipEvents=[],changes=[];
const holder={alive:true,root:{index:10},
    snapshot:{position:{x:0,y:1,z:0}}};
const env={
    Script:class {},
    Player:{paused:false,index:10,entityId:"10",config:{},
        eye:()=>({x:0,y:1,z:0})},
    Input:{mouseDown:()=>false,isDown:()=>false},
    Camera:{mode:()=>"third_person"},
    NorthStar:{modules:{engine:{Keys:{R:82}}}},
    Contracts:{vector:()=>{},options:x=>x,identifier:id=>id},
    Factory:{prefab:(ref)=> {
        const gun={alive:true,root:{index:100+spawns.length},
            destroy(){this.alive=false;}};
        spawns.push({ref,gun});return gun;
    }},
    Scene:{attachToBone:()=>{},detachFromBone:()=>{},
        playAnimation:()=>{},get:()=>null},
    Logger:{info:()=>{},warn:()=>{}},
    WeaponEffects:{kick:()=>{},resetMotion:()=>{},advanceMotion:()=>{}},
    WeaponBallistics:{solve:args=>{
        shots.push(args);
        return {muzzle:{x:0,y:1,z:0},
            barrelDirection:{x:0,y:0,z:1},
            direction:{x:0,y:0,z:1},hit:null,blocked:false};
    }}
};
vm.runInNewContext([
    src("weapon/profile_validation.js"),src("weapon/weapon.js"),
    src("weapon/catalog.js"),
    src("weapon/stat_rules.js"),
    src("pickup/inventory.js"),src("player/inventory.js"),
    src("weapon/inventory.js"),src("weapon/damage.js"),
    src("weapon/explosions.js"),src("weapon/accessories.js"),
    src("weapon/projectile_contacts.js"),src("weapon/projectiles.js"),
    src("weapon/replication.js"),
    "globalThis.Weapon=Weapon;globalThis.WeaponInventory=WeaponInventory;"+
    "globalThis.WeaponProjectiles=WeaponProjectiles;"+
    "globalThis.WeaponReplication=WeaponReplication;"+
    "globalThis.WeaponController=WeaponController;"+
    "globalThis.PlayerInventory=PlayerInventory;"
].join("\n"),env,{filename:"weapon_runtime_smoke.js"});
const {Weapon}=env;
const base={prefab:"prefabs/weapons/pistol.nprefab",displayName:"Pistol",
    grip:{bone:"r_hand_prop_attachment"},
    muzzleLocal:{x:0,y:0,z:0.2},emitCasing:false,
    magazineSize:12,reserveAmmo:36,roundsPerSecond:6,
    reloadSeconds:1,range:100,sweepRadius:.05,fireMode:"semi",
    damage:40,minimumDamage:10,damageFalloffStart:20,
    damageFalloffEnd:80,accuracyDegrees:2,aimAccuracyDegrees:.5};
const smg={...base,prefab:"prefabs/weapons/smg.nprefab",
    magazineSize:30,reserveAmmo:90,fireMode:"burst",burstSize:3};
assert.equal(Weapon.register("pistol",base).magazineSize,12);
Weapon.register("smg",smg);
assert.deepEqual(Array.from(Weapon.catalog()),["pistol","smg"]);
assert.throws(()=>Weapon.register("pistol",base),/already registered/);
assert.throws(()=>Weapon.register("bad id",base),/stable identifier/);
assert.equal(Object.isFrozen(Weapon.get("pistol")),true);
Weapon.registerComponent("extended_mag",{
    slot:"magazine",allowedWeapons:["pistol"],
    modifiers:{magazineSize:6,damage:5,minimumDamage:2,
        accuracyDegrees:-.5,aimAccuracyDegrees:-.2}
});
Weapon.registerComponent("optic",{slot:"optics",allowedWeapons:["pistol"]});
const inv=Weapon.createInventory({holder:()=>holder,playerDriven:false});
assert.equal(inv.disposed,false);
const stop1=inv.on("equipped",event=>equipEvents.push(event.id));
inv.on("ammo",event=>changes.push(event.state.ammo));
inv.give("pistol");
inv.give("smg");
assert.equal(inv.state("pistol").ammo,12);
inv.install("pistol","extended_mag");
inv.install("pistol","optic");
assert.throws(()=>inv.install("smg","extended_mag"),/incompatible/);
assert.throws(()=>inv.install("pistol","extended_mag"),/occupied/);
assert.equal(inv.state("pistol").components.length,2);
assert.equal(inv.stats("pistol").magazineSize,18);
assert.equal(inv.stats("pistol").damage,45);
assert.equal(inv.stats("pistol").minimumDamage,12);
assert.equal(inv.stats("pistol").accuracyDegrees,1.5);
assert.equal(inv.stats("pistol").aimAccuracyDegrees,.3);
assert.equal(Object.isFrozen(inv.stats("pistol")),true);
Weapon.registerComponent("invalid_barrel",{
    slot:"barrel",allowedWeapons:["pistol"],
    modifiers:{damage:-100}
});
assert.throws(()=>inv.install("pistol","invalid_barrel"),/invalid runtime stats/);
assert.equal(inv.state("pistol").components.length,2,
    "Invalid modifier install must roll back atomically");
assert.equal(inv.equip("pistol").ammo,12);
assert.equal(spawns.length,1);
assert.equal(spawns[0].ref,base.prefab);
// Live attachment modifiers must update this exact weapon (no duplicate
// pistol and no stale stats until a manual re-equip).
const firstController=inv.controller;
Weapon.registerComponent("live_trigger",{
    slot:"trigger",allowedWeapons:["pistol"],
    modifiers:{damage:4,accuracyDegrees:-.25}
});
inv.install("pistol","live_trigger");
assert.equal(inv.controller,firstController);
assert.equal(spawns.length,1);
assert.equal(inv.stats("pistol").damage,49);
assert.equal(inv.stats("pistol").accuracyDegrees,1.25);
assert.equal(inv.setComponentActive("pistol","trigger",false).components
    .find(c=>c.slot==="trigger").active,false);
assert.equal(inv.stats("pistol").accuracyDegrees,1.5);
assert.equal(inv.controller,firstController);
assert.equal(spawns.length,1,"Numerical toggle must not rebuild pistol");
assert.equal(inv.setComponentActive("pistol","trigger",false),false);
assert.throws(()=>inv.setComponentActive("pistol","trigger",1),/boolean/);
assert.equal(inv.setComponentActive("pistol","trigger",true).components
    .find(c=>c.slot==="trigger").active,true);
assert.equal(inv.stats("pistol").accuracyDegrees,1.25);
assert.equal(inv.fire(),true);
assert.equal(inv.state("pistol").ammo,11);
assert.equal(changes.at(-1),11);
assert.equal(inv.removeComponent("pistol","trigger"),true);
assert.equal(inv.controller,firstController);
assert.equal(inv.stats("pistol").accuracyDegrees,1.5);
assert.equal(shots.length,1);
assert.equal(shots[0].spreadDegrees,1.25);
assert.equal(shots[0].shotSerial,1);
inv.update(.2);
assert.equal(inv.fire(),true);
assert.equal(inv.state("pistol").ammo,10);
inv.equip("smg");
assert.equal(spawns[0].gun.alive,false);
assert.equal(spawns.length,2);
assert.equal(inv.equipped,"smg");
assert.equal(inv.state("pistol").ammo,10,"Ammo survives weapon switching");
assert.equal(inv.equip("pistol").ammo,10);
assert.equal(spawns[1].gun.alive,false);
assert.equal(spawns.length,3);
assert.equal(inv.state("pistol").ammo,10);
assert.equal(inv.reload(),true);
inv.update(.2);
assert.equal(inv.cancelReload(),true);
assert.equal(inv.cancelReload(),false);
assert.equal(inv.state("pistol").ammo,10);
assert.equal(inv.state("pistol").reserveAmmo,36);
assert.equal(inv.reload(),true);
for(let i=0;i<4;++i)inv.update(.26);
assert.equal(inv.state("pistol").ammo,18);
assert.equal(inv.state("pistol").reserveAmmo,28);
const switchedController=inv.controller;
assert.equal(inv.removeComponent("pistol","magazine"),true);
assert.equal(inv.controller,switchedController);
assert.equal(inv.state("pistol").ammo,12,
    "Shrinking a live magazine preserves only rounds that fit");
assert.equal(inv.state("pistol").reserveAmmo,34,
    "Excess live magazine rounds return to reserve");
assert.equal(inv.removeComponent("pistol","optics"),true);
assert.equal(inv.removeComponent("pistol","optics"),false);
assert.deepEqual(equipEvents,["pistol","smg","pistol"]);
assert.equal(stop1(),true);
assert.equal(inv.take("pistol"),true);
assert.equal(inv.equipped,null);
assert.equal(inv.state("pistol"),null);
inv.equip("smg");
const count=shots.length;
// One trigger press issues exactly three scheduled shots, not an auto spray.
let trigger=true;
const burst=Weapon.createInventory({holder:()=>holder,
    controls:()=>({trigger,reload:false})});
burst.give("smg");
burst.equip("smg");
burst.update(.01);
for(let i=0;i<6;++i)burst.update(.2);
assert.equal(shots.length-count,3);
trigger=false;burst.update(.2);
trigger=true;burst.update(.2);
assert.equal(shots.length-count,4,"new trigger starts a new burst");
burst.dispose();
assert.equal(burst.disposed,true);
// An authored FiringPattern can enforce spacing BETWEEN bursts without
// slowing the rounds within a burst. Retriggering during lock is ignored.
Weapon.register("locked_smg",{...smg,burstCooldownSeconds:.8});
let burstHeld=true;
const locked=Weapon.createInventory({holder:()=>holder,
    controls:()=>({trigger:burstHeld,reload:false})});
locked.give("locked_smg");
locked.equip("locked_smg");
const beforeLocked=shots.length;
locked.update(.01);
locked.update(.2);
locked.update(.2);
assert.equal(shots.length-beforeLocked,3);
burstHeld=false;locked.update(.01);
burstHeld=true;locked.update(.01);
assert.equal(shots.length-beforeLocked,3,
    "Retrigger during burst cooldown must not queue another group");
burstHeld=false;locked.update(.5);locked.update(.5);
burstHeld=true;locked.update(.01);
assert.equal(shots.length-beforeLocked,4);
locked.dispose();
assert.throws(()=>burst.give("pistol"),/disposed/);
assert.equal(inv.dispose(),true);
assert.equal(inv.dispose(),false);
assert.equal(inv.list().length,0);
// Production contracts: shared caliber pool, multiple serials, AI selection,
// world drop, native component socket and transactional save-game restoration.
Weapon.registerAmmoType("nine_mm",{capacity:300});
const shared={...smg,ammoType:"nine_mm",reserveAmmo:40,
    worldPrefab:"prefabs/weapons/smg_ground.nprefab",
    priority:5,tags:["automatic"],effectiveRange:45};
Weapon.register("shared_smg",shared);
const owner=Weapon.createInventory({holder:()=>holder,ownerId:"npc.42"});
const first=owner.give("shared_smg");
const second=owner.give("shared_smg");
assert.equal(first.id,"shared_smg");
assert.notEqual(second.id,first.id);
assert.equal(owner.list().length,2);
assert.equal(owner.ammo("nine_mm"),40,
    "A second gun must not mint another reserve ammo grant");
assert.equal(owner.state(second.id).reserveAmmo,40);
assert.equal(owner.equip(first.id).ammo,30);
assert.equal(owner.fire(),true);
assert.equal(owner.state(first.id).ammo,29);
assert.equal(owner.equip(second.id).ammo,30);
assert.equal(owner.state(first.id).ammo,29);
assert.equal(owner.fire(),true);
assert.equal(owner.ammo("nine_mm"),40);
assert.equal(owner.recommend({distance:25,preferredTags:["automatic"]}).id,
    first.id,"Tie break must be stable per instance ID");
assert.equal(owner.recommend({distance:200,allowUnloaded:false}).id,
    first.id,"Recommendation is deterministic and non-mutating");
owner.unequip();
assert.equal(owner.addAmmo("nine_mm",5),45);
assert.equal(owner.state(first.id).reserveAmmo,45);
assert.equal(owner.addAmmo("nine_mm",400),300,
    "Pool may saturate but must not overflow");
const save=owner.saveState();
assert.equal(save.schemaVersion,2);
assert.equal(save.items.length,2);
assert.ok(Object.isFrozen(save.items));
const restored=Weapon.createInventory({holder:()=>holder,ownerId:"npc.42"});
assert.equal(restored.loadState(save),null);
assert.equal(restored.list().length,2);
assert.equal(restored.ammo("nine_mm"),300);
assert.equal(restored.state(first.id).ammo,29);
assert.throws(()=>restored.loadState(save),/empty, unequipped/);
const tampered=JSON.parse(JSON.stringify(save));
tampered.ammoPools[0].amount=9999999;
const empty=Weapon.createInventory({holder:()=>holder,ownerId:"npc.42"});
assert.throws(()=>empty.loadState(tampered),/serialized ammo pool/);
assert.equal(empty.list().length,0,"A failed restore cannot partially mutate");
restored.dispose();
empty.dispose();

// A component visual uses the real bone attachment API. Weapon physics
// still has one equipped gun; a visual is never its independent ballistics.
const visuals=[];
env.Scene.get=index=>({index,position:{x:1,y:1,z:2}});
env.Scene.attachToBone=(...args)=>{visuals.push(args);return true;};
env.Scene.detachFromBone=()=>true;
Weapon.registerComponent("scope_view",{
    slot:"optics",allowedWeapons:["shared_smg"],
    visualPrefab:"prefabs/attachments/scope.nprefab",
    socket:"optic_socket"
});
const equipped=Weapon.createInventory({holder:()=>holder});
const scopeGun=equipped.give("shared_smg");
equipped.install(scopeGun.id,"scope_view");
const spawnedBefore=spawns.length;
equipped.equip(scopeGun.id);
assert.equal(spawns.length,spawnedBefore+2,
    "One gun and one visual child; no duplicate firearm");
assert.equal(visuals.at(-1)[2],"optic_socket");
const scopeVisual=spawns.at(-1).gun;
const scopeController=equipped.controller;
// A live visual attachment is staged without duplicating the gun. Removing
// it replaces only visual children and retains the same WeaponController.
const gunEntity=spawns.at(-2).gun;
Weapon.registerComponent("laser_visual",{
    slot:"underbarrel",allowedWeapons:["shared_smg"],
    visualPrefab:"prefabs/attachments/laser.nprefab",
    socket:"laser_socket"
});
equipped.install(scopeGun.id,"laser_visual");
assert.equal(equipped.controller,scopeController);
assert.equal(gunEntity.alive,true);
assert.equal(scopeVisual.alive,false);
const liveLaser=spawns.at(-1).gun;
assert.equal(liveLaser.alive,true);
equipped.removeComponent(scopeGun.id,"underbarrel");
assert.equal(liveLaser.alive,false);
let scopeVisualCurrent=spawns.at(-1).gun;
assert.equal(scopeVisualCurrent.alive,true);
const liveCountBefore=spawns.length;
equipped.setComponentActive(scopeGun.id,"optics",false);
assert.equal(scopeVisualCurrent.alive,false);
assert.equal(equipped.state(scopeGun.id).components[0].active,false);
assert.equal(equipped.controller,scopeController);
assert.equal(gunEntity.alive,true);
assert.equal(spawns.length,liveCountBefore,
    "Deactivation must not create another actor");
equipped.setComponentActive(scopeGun.id,"optics",true);
scopeVisualCurrent=spawns.at(-1).gun;
assert.equal(scopeVisualCurrent.alive,true);
assert.equal(equipped.state(scopeGun.id).components[0].active,true);
assert.equal(equipped.controller,scopeController);
Weapon.registerComponent("failed_visual",{
    slot:"underbarrel",allowedWeapons:["shared_smg"],
    visualPrefab:"prefabs/attachments/failed.nprefab",
    socket:"broken_socket"
});
const oldAttach=env.Scene.attachToBone;
env.Scene.attachToBone=(...args)=>
    args[2]==="broken_socket"?false:oldAttach(...args);
assert.throws(()=>equipped.install(scopeGun.id,"failed_visual"),
    /socket is unavailable/);
env.Scene.attachToBone=oldAttach;
assert.equal(equipped.controller,scopeController);
assert.equal(scopeVisualCurrent.alive,true,
    "A failed hot attachment install must preserve the old visual");
assert.equal(equipped.state(scopeGun.id).components.length,1,
    "A failed hot attachment install must roll back the slot");
// Inactive modules may be owned but not rendered. A failed power-on
// must never leak a prefab or leave an unusable component "active".
equipped.install(scopeGun.id,"failed_visual",{active:false});
assert.equal(equipped.state(scopeGun.id).components
    .find(c=>c.slot==="underbarrel").active,false);
env.Scene.attachToBone=(...args)=>
    args[2]==="broken_socket"?false:oldAttach(...args);
assert.throws(()=>equipped.setComponentActive(scopeGun.id,"underbarrel",true),
    /socket is unavailable/);
env.Scene.attachToBone=oldAttach;
assert.equal(equipped.state(scopeGun.id).components
    .find(c=>c.slot==="underbarrel").active,false,
    "Failed activation rolls back the active flag");
assert.equal(scopeVisualCurrent.alive,true);
assert.equal(equipped.controller,scopeController);
equipped.removeComponent(scopeGun.id,"underbarrel");
equipped.unequip();
assert.equal(scopeVisualCurrent.alive,false,
    "The surviving visual child is destroyed on unequip");
const dropped=equipped.drop(scopeGun.id,{x:1,y:1,z:2});
assert.equal(dropped.alive,true);
assert.equal(equipped.has(scopeGun.id),false);
dropped.destroy();
equipped.dispose();
owner.dispose();
// General Player.inventory owns both stacks and weapon instance records.
const sharedItems=env.PlayerInventory.forOwner("player.45",{
    holder:()=>holder,playerDriven:true,slots:8
});
assert.equal(env.PlayerInventory.forOwner("player.45"),sharedItems);
assert.equal(sharedItems.add("medkit",2),true);
assert.equal(sharedItems.add("quest.key",1),true);
const placed=sharedItems.giveWeapon("shared_smg");
assert.equal(sharedItems.weapons.has(placed.id),true);
assert.equal(sharedItems.count("medkit"),2);
assert.equal(sharedItems.count("nine_mm"),40);
assert.equal(sharedItems.add("nine_mm",3),true);
assert.equal(sharedItems.count("nine_mm"),43);
assert.equal(sharedItems.take("nine_mm",2),true);
assert.equal(sharedItems.count("nine_mm"),41);
assert.ok(sharedItems.list().some(x=>x.kind==="weapon" &&
    x.definitionId==="shared_smg"));
assert.ok(sharedItems.list().some(x=>x.kind==="stack" &&
    x.item==="medkit" && x.count===2));
assert.ok(sharedItems.list().some(x=>x.kind==="ammo" &&
    x.item==="nine_mm" && x.count===41));
assert.equal(sharedItems.take("medkit",1),true);
assert.equal(sharedItems.count("medkit"),1);
const serializedItems=sharedItems.saveState();
assert.equal(serializedItems.stacks.length,2);
assert.equal(serializedItems.equipment.items.length,1);
assert.equal(env.PlayerInventory.releaseOwner("player.45"),true);
assert.equal(sharedItems.disposed,true);
assert.notEqual(env.PlayerInventory.forOwner("player.45"),sharedItems);
env.PlayerInventory.releaseOwner("player.45");

// Projectile archetypes require the actual native physics adapter.
// Without it, a scripted gun must not spend ammo or create a fake hit.
const projectile=env.WeaponProjectiles;
projectile.register("grenade",{kind:"explosive",speed:35,
    gravity:9.81,lifetime:4,radius:.09,damage:75});
assert.equal(projectile.available("grenade"),false);
const rocket={...base,enabled:true,projectileType:"grenade",emitCasing:false};
const launcher=new env.WeaponController({profile:()=>rocket,holder:()=>holder});
launcher.start();
const beforeRounds=launcher.ammo;
const beforeShots=shots.length;
assert.equal(launcher.fire(),false);
assert.equal(launcher.ammo,beforeRounds);
const created=[];
env.Scene.attachmentPoint=(_id,pt)=>({...pt});
env.Scene.get=index=>index===888?
    {index,id:"889",mass:1,position:{x:0,y:0,z:0}}:
    {index,position:{x:1,y:1,z:2}};
const provider=projectile.provide({spawn:request=>{
    created.push(request);return {entityIndex:888};
}});
assert.equal(projectile.available("grenade"),true);
assert.equal(launcher.fire(),true);
assert.equal(launcher.ammo,beforeRounds-1);
assert.equal(shots.length,beforeShots,
    "Projectile launches may not accidentally trace a second hitscan");
assert.equal(created[0].archetype.kind,"explosive");
assert.ok(created[0].direction.z>0);
launcher.stop();
assert.equal(provider.dispose(),true);
assert.equal(projectile.available("grenade"),false);
// State protocol over a transport adapter. Transport identity/trust must
// still be enforced by the native network provider in a real multiplayer game.
const endpoints=new Map();
const transport={
    publish:(channel,packet)=>{
        for(const fn of endpoints.get(channel)??[])fn(packet);
    },
    subscribe:(channel,fn)=>{
        if(!endpoints.has(channel))endpoints.set(channel,new Set());
        endpoints.get(channel).add(fn);
        return ()=>endpoints.get(channel).delete(fn);
    }
};
const replica=Weapon.createInventory({ownerId:"peer.8"});
const receiving=new env.WeaponReplication({
    inventory:replica,transport,role:"replica",channel:"weapons.8"
});
const authority=Weapon.createInventory({ownerId:"peer.8"});
const publishing=Weapon.connectReplication({
    inventory:authority,transport,role:"authority",channel:"weapons.8"
});
authority.give("shared_smg");
const firstPacket=authority.saveState();
assert.equal(receiving.pendingRevision,firstPacket.revision);
assert.equal(receiving.apply(),true);
assert.equal(replica.list().length,1);
assert.equal(replica.state("shared_smg").reserveAmmo,40);
assert.equal(receiving.receive(JSON.stringify(firstPacket)),false,
    "Replay packet cannot roll an authoritative snapshot back");
authority.give("shared_smg");
assert.equal(receiving.pendingRevision,authority.revision);
assert.throws(()=>receiving.apply(),/empty, unequipped/,
    "Live remote actor needs safe-tick native ECS snapshot application");
assert.equal(publishing.dispose(),true);
assert.equal(receiving.dispose(),true);
replica.dispose();authority.dispose();
assert.equal(Weapon.unregister("pistol"),true);
assert.equal(Weapon.unregisterComponent("optic"),true);
console.log("PASS Engine.Weapon v2: shared ammo, serials, NPC ranking, component prefab, physical drop, projectile provider, state codec and replication");
