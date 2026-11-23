# Engine.Weapon — weapon subsystem

Reviewed reference: weapons(2).zip (159 archive entries, with weapon info,
inventory, component, animation, firing-pattern and projectile managers).
Third-party copyrighted code is not copied into NorthStarCpp.

## Architecture

Engine.Weapon (same singleton facade as API.Weapon) registers immutable weapon
profiles and component definitions. It creates per-owner WeaponInventory
objects. An inventory owns selection, ammo/reserve, components and subscriptions.
When equipped, ONE existing WeaponController performs the real firing, YCD,
NAC, Physics, WeaponBallistics, particles and socket attachment. There is no
second projectile solver, dummy gun or artificial camera weapon.

Legacy API.weapon and Factory.weapon still return WeaponController.

## API example

    import { Engine } from "@northstar/engine";
    Engine.Weapon.register("pistol", {
      prefab:"prefabs/weapon/pistol.nprefab", displayName:"Pistol",
      grip:{bone:"r_hand_prop_attachment"},
      muzzleLocal:{x:0,y:.066,z:.238}, ejectionLocal:{x:.047,y:.064,z:.035},
      magazineSize:12, reserveAmmo:48, roundsPerSecond:5,
      reloadSeconds:1.8, range:110, sweepRadius:.055, fireMode:"semi"
    });
    const inv=Engine.Weapon.createInventory({
      holder:()=>actor,
      controls:()=>({trigger:ai.trigger,reload:ai.reload}),
      aim:()=>({mode:"sight",eye:ai.eye,direction:ai.forward})
    });
    inv.give("pistol"); inv.equip("pistol");
    // Gameplay tick: inv.update(dt);
    // Scene teardown: inv.dispose();

Public methods: Weapon.register/get/catalog/unregister,
registerComponent/component/components/unregisterComponent, createInventory.
Inventory.give/take/has/list/state/equip/unequip/fire/reload/update/install/
removeComponent/on/dispose. Events: added, removed, equipped, unequipped,
ammo, fired, hit, reload, reloaded, component.

Components have exclusive slots, allowedWeapons restrictions and additive
stat modifiers, including damage, distance falloff, accuracy and burst delay.
Active component updates are applied immediately to the same controller
without a second firearm. Visual attachment changes are staged atomically;
stale/invalid sockets roll back. Shot cadence and inventory ammo are retained.

## Limitations

This remains an integration foundation, not full parity with the archive.
Shared ammo pools, duplicate guns, optional component visuals, NPC selection
and projectile descriptors exist. Native area/explosive damage, production
vehicle turret ownership, multiplayer shot prediction and rollback do not.
Health and armor remain gameplay-owned; the SDK reports damage as hit data.
GPU pixel/readback testing remains a separate acceptance gate.

## QA

    python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
    node tests/engine_weapon_api_smoke.cjs
    node tests/weapon_stat_pipeline_smoke.cjs
    node tests/engine_api_oop_smoke.cjs
    node tests/engine_api_modularity_smoke.cjs
    node tests/weapon_controller_aim_smoke.cjs
    node tests/abby_pistol_demo_smoke.cjs

## Weapon Framework v2 (production contracts)

The original 159-entry source archive was reviewed for subsystem separation,
especially AmmoItemRepository, WeaponItemRepository, PedInventory,
PedWeaponSelector, weapon attachments, projectile info and weapon observers.
No copyrighted C++ implementation was copied.

### Shared ammunition and serial-numbered instances

- Weapon.registerAmmoType("nine_mm",{capacity:300,kind:"standard"}) registers
  immutable ammunition metadata. Each WeaponInventory stores a shared pool
  per ammunition type; compatible guns draw from the same pool.
- A second inventory.give("smg") creates another uniquely identified instance
  (e.g. smg#1); each item keeps its own magazine and component slots.
  The first grant seeds an ammo pool; duplicate grants do not mint reserve
  ammunition unless reserveAmmo is explicitly provided.
- inventory.ammo(type), inventory.addAmmo(type,count), inventory.list(),
  inventory.state(instanceId) expose current values.
- The active controller caches reserve ammo; to prevent duplicate ammunition
  during reload, editing its shared pool requires unequipping first.

### Native component prefabs and physical drops

Registered components may declare visualPrefab and a required skeleton
socket (plus offset/rotation), and their prefab receives physics:"visual".
The original weapon prefab is the parent of that visual attachment.
Equipping rolls back newly created components if socket binding fails.
Unequipping explicitly detaches/destroys all component visuals.
Actual socket support for a specific rigid weapon must be confirmed in the
running engine; metadata does not conjure a socket. Only supported rigged
assets can succeed.

Weapon definitions can specify worldPrefab. inventory.drop(instanceId,position)
instantiates its physically authored world prefab and transfers the item from
inventory only after successful spawning.

### NPC choice and deterministic saves

inventory.recommend({distance,preferredTags,allowUnloaded}) ranks owned
weapons using effectiveRange, maximum range, authored priority, tag match and
available ammo. It is deterministic and side-effect-free. equipBest() is an
explicit decision; no AI firing is triggered by ranking.

saveState() yields an immutable v2 packet containing ownerId, revision,
instance IDs, magazine state, component slots and ammo pool values.
loadState() validates the complete packet before mutation; it rejects invalid
values, duplicate items and changes to nonempty/equipped actors. It does not
attempt live ECS or physics rollback.

### Native projectile provider contract

WeaponProjectiles.register(id,{kind,speed,gravity,lifetime,radius,damage})
describes ballistic, thrown or explosive archetypes. provide(adapter) requires
a native/physics adapter whose spawn() returns entityIndex of a real positive-
mass Scene actor. launch() derives its muzzle and direction from the native
skeletal socket, delegates physics to the provider and verifies the receipt.

A missing or failed provider rejects the shot without spending a round.
Projectile shots do not also run hitscan. This is a safety/consistency contract,
not a built-in physical projectile solver. No native explosive-damage provider
is installed automatically. A real game provider must own lifetime,
contact damage, explosion effects and cleanup.

### Network packet staging

WeaponReplication.connectReplication via Engine.Weapon.connectReplication()
creates a transport-neutral authority or replica with explicit publish and
subscribe callbacks. Authority sends versioned owner-scoped JSON packets.
Replicas reject stale/replayed revisions, stage valid packets and apply them
only when inventory is empty/unequipped. Native network authorization,
bandwidth policy, snapshot buffering, live actor interpolation, hit prediction
and rollback are NOT implemented. A user-supplied transport callback by itself
is not proof of a secure network link.

### Test gates

    node tests/engine_weapon_api_smoke.cjs
    node tests/engine_api_oop_smoke.cjs
    node tests/engine_api_modularity_smoke.cjs
    node tests/weapon_controller_aim_smoke.cjs
    node tests/abby_pistol_demo_smoke.cjs

These are script/contract tests, not GPU or network soak tests. Vulkan ADS
visibility and live multiplayer remain explicit acceptance blockers.

## Canonical owner: Player.inventory

The authoritative container of an actor is `PlayerInventory`, accessible as
`Player.inventory` for the possessed Pawn and
`PlayerInventory.forOwner(ownerId)` for NPCs and other actors.
`Engine.player.inventory` resolves to the same object. This replaces the
old assumption that every item belongs to `WeaponInventory`:

- `Player.inventory.add("bandage",2)` and `take("bandage")` store ordinary items
- `Player.inventory.giveWeapon("demo.pistol")` stores a uniquely identified gun
- `Player.inventory.weapons.equip(id)` activates the existing WeaponController
- `Player.inventory.list()` includes stacks, ammunition and weapon instances
- `PickupSystem({inventory:Player.inventory})` uses the same owner state

The old `WeaponInventory` API remains temporarily for backwards compatibility,
but its item/ammopool backing maps now belong to `PlayerInventoryStorage`.
Only `WeaponController` executes shots. Do not create a second bag for
world pickups or use weapon definitions as a substitute for owned items.

AbbyPistolDemo no longer spawns an equipped weapon at startup. Its original
pistol prefab is streamed onto the floor as an interactive world pickup and
is transferred into `Player.inventory` only after pressing E.


## Weapon Framework v3 — data-driven combat (2026-11-19)

The 159-entry reference (weapons(2).zip) was reviewed by subsystem:
WeaponInfo/AmmoInfo, PedInventory/WeaponItem, WeaponComponent,
FiringPattern, WeaponDamage and projectile/FX infrastructure.
Their separation inspired the new contracts below; no reference C++
code was copied into NorthStarCpp.

### Unified, optional weapon statistics

Every weapon can author damage, minimumDamage, damageFalloffStart,
damageFalloffEnd, accuracyDegrees, aimAccuracyDegrees and
burstCooldownSeconds. All are optional, with legacy zero spread and
no forced health mutation. The dispersion cone spans 0..20 degrees;
the ADS cone cannot exceed hip-fire accuracy; the damage falloff
interval is bounded by the weapon's maximum range.

Component definitions support additive modifiers to these fields in
addition to existing magazine size, rounds-per-second, reload time,
range and sweep radii. WeaponInventory.stats(id) returns a frozen
snapshot of the combined numeric profile. Invalid combinations are
rejected before equipment changes are committed.

### Ballistic origin and damage responsibility

WeaponBallistics.solve takes optional spreadDegrees and shotSerial.
An index-based deterministic cone rotates the real muzzle-origin ray.
The camera still chooses the FPS target; it never becomes a fake
physical bullet source. With zero spread existing exact ADS aim is
preserved. WeaponBallistics.impact computes immutable per-hit damage
and distance from the real shotRay and collision fraction, with linear
falloff to the authored minimum. The WeaponController onHit event
carries damage, distance and impact alongside hit/shot/target/weapon.
The game owns health, armor and hit reaction policy.

### Live weapon composition and reliable firing

WeaponController.reconfigure allows stat/ammo changes on the active
weapon without destroying the prefab or attachment. Installing
components on an equipped gun applies stats immediately. Stat-only
changes leave visual children unchanged; visual changes are staged
and old children are released only after all sockets succeed.
Failed attachments roll back and shrinking magazines return excess
ammo to reserve subject to pool capacity. Weapon fire now requires
a valid socket/physics solution before spending ammo, triggering
fire animation, NAC, recoil, VFX or committing the shot counter.

Burst mode also supports an optional pause between full bursts
via burstCooldownSeconds independently of per-round cadence.

AbbyPistolDemo and the template now have damage 35, minimumDamage 16,
falloff 25..95 m and zero hip/ADS spread. Thus the original
iron-sight calibration is retained.

### Evidence and limitations

- 12/12 Node smoke tests passed across inventory/components,
  damage, accuracy, ADS, physical pickup, recoil, shell effects and SDK.
- 4/4 targeted CTest cases passed; bootstrap composer --verify passed.
- out/build/northstarcpp_player.exe and
  out/build/northstarcpp_editor_qt.exe built successfully.
- Native Player reached READY, and V8 confirmed combat profile values
  plus availability of impact, stats and reconfigure methods.

Not a full production weapon engine yet: automatic target health/armor
application, native explosion/area damage, secure multiplayer shot
prediction, animation-notify reload phase, projectile lifecycle policy,
and pixel-level render parity/long-play testing remain open.
The older out/q7 binary and production dist were not replaced.
No commit or push was performed.


### Reference component lifecycle: active modules and interrupted reload

The reference archive distinguishes an installed component from its active
runtime state (flashlight, laser and scope), and supports interruptible
reload animations. NorthStar's inventory now exposes:

- inventory.setComponentActive(instanceId, slot, active): atomically toggle
  an installed part without removing its ownership record. Inactive
  components do not contribute numerical modifiers or spawn visual
  children. The action is persisted by the existing v2 inventory snapshots,
  and emits a component event with action=activated/deactivated.
- inventory.cancelReload(): explicitly stop a pending magazine reload;
  reserve and magazine ammunition are not modified. Emits reloadCancelled.
  The controller also provides cancelReload() for weapon-owned AI actions.
- Installing/removing an inactive visual component performs no unnecessary
  mesh teardown; activating a component stages all desired visual children
  before changing the live scene. If a required socket is unavailable,
  both the state flag and visuals roll back.

Stat validation has been moved from the actor-owned inventory into
weapon/stat_rules.js and included in the canonical SDK manifest. The
inventory fragment remains below the 32 KiB module budget; the generated
bootstrap contains 44 ordered source fragments.

Important boundary: the component active flag currently controls stats and
socket-attached visuals. It does not by itself implement native light beams,
a flashlight's illumination/shadows, laser spot collision, scope optical
zoom, thermal/night-vision processing or suppressor-specific audio. Those
need renderer/audio provider integrations and their own GPU QA.

Tests now cover stat-only activation, visual activation and deactivation,
socket-failure rollback, component identity persistence, reload
cancellation, and stable ammunition under reload interruption.


### Post-build regression (2026-11-19)

- 12/12 targeted Node tests passed after the stat validation split and
  toggle/interrupt regression coverage.
- 5/5 targeted CTest passed, including northstarcpp_nsp_verify and
  the two weapon-specific CTest registrations.
- out/build/northstarcpp_player.exe and
  out/build/northstarcpp_editor_qt.exe built successfully after the final
  changes, with the SDK manifest containing 44 fragments.
- Native Vulkan Player reached READY and logged weapon.v31.qa PASS
  for damage, impact(), inventory.stats(), setComponentActive(),
  WeaponController.cancelReload() and WeaponInventory.cancelReload().
- This is a native script/startup acceptance, not a verified visual
  lighting/laser/scope or pixel-level GPU parity test.


## Weapon Framework v4 — native contact and damage architecture (2026-11-19)

This increment builds directly on the previous v3 weapon stat/attachment
framework, not a parallel project-local firearm implementation. The canonical
V8 manifest now includes weapon/damage.js, weapon/explosions.js,
weapon/accessories.js and weapon/projectile_contacts.js before the projectile
controller, with strict file-size budgets.

### Health, armor and direct-hit ownership

Engine.weaponDamage / NorthStar.modules.engine.WeaponDamage registers
opt-in, damageable actors by both stable numeric string ID and current native
scene index. Every damage call checks Scene.get(index).id before mutation;
a recycled scene slot cannot inherit someone else's HP. Health, maximum HP,
armor, absorption, team membership, friendly-fire policy, invulnerability,
once-only death callbacks and bounded per-target shot deduplication are
supported. restore() accepts validated saved HP/armor; a project must explicitly
persist these values and unregister actors during scene teardown.

WeaponController applies a computed muzzle-origin hit to registered damage
receivers and carries damageResult in its existing onHit callback. Unregistered
scenery still receives usual material/impact physics but not imaginary health
changes. This is a real gameplay damage receiver, not yet a native FLECS health
component with built-in persistence or network-authoritative damage rights.

### Radial explosions and physically spawned projectiles

Engine.weaponExplosions / WeaponExplosions.detonate performs bounded radial
damage across registered actors, linear falloff, source-team checks, native
line-of-sight raycasts and optional Jolt impulses. Native VFX.explosions.emit
runs only if supported and never controls whether damage is applied.

WeaponProjectiles.register now supports blastRadius, blastImpulse and
minimumDamage for explosive archetypes. Blast radius defaults to zero for
compatibility: a legacy "explosive" label alone does not create an automatic
AoE. When an explicit positive blastRadius is requested, the native provider
must expose spawn() and despawn(), and Physics.onContacts must be available.
The spawned body must have positive native mass and stable entity ID.
weapon/projectile_contacts.js tracks it for at most its specified lifetime,
detonates at most once after a genuine Begin + Block native contact, and
removes the body through the provider. Missing despawn/contact support causes
the shot to fail, not a fictional explosion or spent round. The dispatcher is
unsubscribed when no tracked projectile remains. The current native contact
ABI includes entity indices but not manifold hit positions; blast origin is
the live projectile body center at contact. There is no automatically
installed grenade/rocket provider or network-owned explosion authority.

### Laser and replaceable graphic accessory providers

Engine.weaponAccessories / WeaponAccessories.traceLaser transforms the
authored weapon-local offset and direction through Scene.attachmentPoint
(real skinned socket), then uses Collision.raycast for a physical surface
position, distance, normal and target index. Missing attachment pose returns
null; it does not invent a camera crosshair position.

WeaponAccessories.provide() accepts explicit laser, flashlight, optic and
thermal update callbacks and a required clear(key) cleanup callback. Active
component effects are propagated from the actor WeaponInventory once per
tick; changing weapons or deactivating the component releases native visual
handles. Component.effect is validated in Weapon.registerComponent(). By
default no GPU provider is installed, so the native spotlight/GPU beam,
projected laser dot, true optical zoom and thermal postprocess **are not**
rendered merely by registering a component. Implement them in the replaceable
Vulkan/D3D12 renderer providers and run GPU readback tests before claiming
those effects completed.

### Suppressors and animation-notify reload

Component descriptors can supply a fireCue NAC clip, fireGainScale and an
emitMuzzleFlash boolean. Equipped weapons resolve these without respawning
the gun; WeaponController selects the authored cue and WeaponEffects omits the
standard muzzle emitter when requested. Tracer, impact, recoil and casing
continue to use the same native physical shot. This is the shared suppressor
audio/VFX contract, not proof that an authored suppression NAC clip exists
for every weapon or that environmental acoustic propagation is implemented.

The optional reloadCommit="notify" profile listens for
animation.notify {entityIndex, name:"magazine_inserted"}. The engine commits
ammunition once at the actual marker and finishes the remaining animation
duration separately. A duplicate marker, unrelated weapon index or
cancelled reload does not refill anything. On missing marker the attempt
times out and cancels without granting rounds. Explicit script callers may
use WeaponController.notifyAnimation() and WeaponInventory.notifyAnimation().
Legacy timer reload remains the default. The V8 callback/contract is ready;
the native YCD/Animation Graph emitter still needs end-to-end integration
and real-marker acceptance.

### Testing / ownership / remaining gates

- All 16 targeted Node tests: direct hit armor/death/deduplication; radial
  blast, LOS and lifetime; native contact-driven projectile lifecycle and
  anti-index-reuse; laser native-socket trace; adapter cleanup; suppressor
  NAC and FX; notify reload; old pickup/inventory/ADS/camera flows; SDK
  modularity. Additional CTest cases are registered for the new services.
- Reusable shared NSP generated via the manifest; no separate project-side
  fake physics or renderer fallback was added.
- Remaining: actual Vulkan/D3D12 light/laser/optic/thermal compositor code,
  YCD notify emission from native Animation Graph, actor health binding to
  native ECS/persistence, physical blast manifold position/occlusion
  acceptance in crowded scenes, acoustic suppressor assets, authoritative
  multiplayer shot prediction/reconciliation and production network security.
- Test output is not a GPU pixel-acceptance result or long-running game soak.
  Do not advertise full visual, audio or network parity with the archive.


### Final v4 verification and build status

As of the v4 implementation pass:

- 16/16 targeted Node.js tests: PASS; includes the retained
  AbbyPistolDemo FPS/TPS ADS, physical pickup and crosshair regression.
- 9/9 targeted CTest: PASS, including NSP verification and all four
  newly registered weapon v4 service tests.
- SDK composition --verify: PASS; 48 canonical modules, each <= 32 KiB.
- Native V8 Vulkan Player: READY, weapon.v4.native.qa PASS for
  WeaponDamage, WeaponExplosions, WeaponAccessories,
  WeaponProjectiles, WeaponController.notifyAnimation and EngineAPI
  service getters. The normal player startup was intentionally
  terminated after the runtime assertions.
- out/build/northstarcpp_player.exe: relinked with current C++ sources.
  Current immutable package pointer:
  out/build/archive/northstar_shared.active ->
  northstar_shared.2bded62fedf6c57847c6.nsp.
- out/build/northstarcpp_editor_qt.exe exists but did not relink
  successfully in the final pass: Windows locked AssetManager.dll
  during the attempted update. This is a remaining GUI build gate.
  No user processes were forcibly terminated.

Unimplemented runtime work remains native flashlight shadows, laser
rasterization/projection, optic/thermal render passes, automatic native
YCD marker emission, production damage ECS storage/persistence and
network prediction/reconciliation. A validated adapter contract or
script smoke is not a claim of native graphics/network production parity.
