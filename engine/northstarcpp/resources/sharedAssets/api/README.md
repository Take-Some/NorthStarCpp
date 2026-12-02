# NorthStarCpp — Embedded JavaScript API

This directory is the **authoritative**, engine-owned JavaScript SDK.
`engine/northstarcpp/CMakeLists.txt` embeds its `.js` and `.d.ts` files
directly into `northstarcpp_runtime`; projects do **not** need a writable
copy of engine API scripts in `sharedAssets/scripts`.

All public, named JavaScript imports come from `@northstar/engine`:

```js
import { Scene, Player, UI, Input, Keys, Events, Script } from "@northstar/engine";
```

The import syntax is intentionally restricted to *static named imports*.
The engine's V8 loader resolves them into the current SDK context.
Do not assume Node.js packages, CommonJS `require`, dynamic imports or
general ECMAScript modules are available inside the runtime.

## Start with one API and one script lifetime

Use `API` to discover engine services and `API.Factory` to create or acquire
objects. Named imports resolve to the same implementations:
`API === Engine`, `API.scene === Scene`, and the compatibility alias
`API.entity === API.scene`. Keep shared behavior in the engine service or in a
registered project recipe; consumers supply options and reuse that implementation.

| Task | Entry point |
| --- | --- |
| Scene, physics, navigation, audio and other services | `API.scene`, `API.physics`, `API.navigation`, `API.audio` |
| Create an object or install a script | `API.Factory` |
| Own a script's event subscriptions | `Script.listen(name, handler)` |
| Schedule work on simulation time | `Script.after(seconds, callback)`, `Script.every(seconds, callback)` |
| Clean up a resource with the script | `Script.own(resource)` |
| Check an optional native feature | `API.capabilities.has(name)` or `API.capabilities.list()` |

A complete root script can manage its subscriptions and timers without a
separate collection of shutdown functions:

```js
import { API, Script } from "@northstar/engine";

class WorldLogic extends Script {
    start() {
        this.listen("world.ready", () => {
            API.logger.info("World is ready");
        });
        this.after(1, () => API.events.emit("world.ready"));
        this.every(5, () => API.logger.debug("World logic is active"));
        this.own(() => API.logger.info("World logic released"));
    }
}

const world = API.Factory.script(WorldLogic);
// Explicit early shutdown is also supported:
// world.uninstall();
```

The native stop event performs the same cleanup automatically. A resource
passed to `own()` more than once is released once per context, in reverse
order of first registration. Resources can be cleanup functions or objects
with `dispose()`, `cancel()`, `uninstall()` or `destroy()`.

For declarative tooling, `Factory.create("script", {Type: WorldLogic})` uses
the same creation method and preserves the script subclass in TypeScript.
The `"entityScript"` recipe additionally takes an `entity` handle.
Custom recipes use `Factory.register("project.name", callback)`; retain its
registration with `this.own(registration)` when it belongs to a script.
Disposing an old registration never removes a newer registration with the
same name, including when both use the same callback.

### Lifetime and error behavior

- A script owns one installation context. A callback from an old installation
  cannot update or uninstall a replacement installation of that instance.
- Disposing a context prevents further work. Its script retires on the next
  lifecycle event, or immediately when disposal happens inside a script callback.
- Errors from script lifecycle callbacks and `Script.listen()` handlers are
  reported and uninstall the affected script. Other scripts can continue.
  Direct `Events.on()` handlers retain their caller-managed error behavior.
- Teardown attempts all remaining releases even when an unsubscribe fails.
  Explicit scope/script/clock teardown reports native cleanup failures after
  draining; script-owned resource errors are reported without interrupting
  the remaining cleanup. A failed logger cannot stop teardown.
- Timers use finite, nonnegative simulation deltas. Long frames keep the script
  installed, with catch-up limited to eight callbacks per repeating timer per
  update. Nested scheduler updates do not advance the same tick again.
- Advanced manual clock users can retain the function returned by
  `Time.attach()` and invoke it to release that attachment. It is idempotent and
  cannot release a newer clock generation. Normal scripts handle this automatically.

`Capabilities.has()` recognizes declared capability names only. Unknown names
return `false`; `Capabilities.require()` throws `EngineCapabilityError`.
Use `Capabilities.list()` for discovery before choosing a provider-dependent path.
The native bridge asks its owning host whether a method is actually registered;
a callable V8 proxy alone does not establish availability. Discovery follows the
same selected service, binding and alias rules as invocation, and observes
registration changes immediately. The `audio.voices` capability additionally
checks the selected provider's voice ABI support.

The bundled host currently has no generic particle emitter, generic asset opener,
channel-specific sphere sweep, or pause-voice implementation. Their capabilities
(`particles.emit`, `assets.open`, `physics.sweepSphereChannel`, and
`audio.pauseVoice`) report `false`. Optional facade calls reject or return their
documented unavailable result before invoking an unbound method.

### Helper types and runtime exports

`PrefabInstance` describes the owned value returned by prefab creation.
`VFXDecals`, `VFXExplosions`, `VFXFire`, `VFXParticles`, and `VFXWeather`
describe the corresponding `VFX` subservices. These are type-only interfaces;
use factory results and `VFX.decals`, `VFX.explosions`, `VFX.fire`,
`VFX.particles`, or `VFX.weather` for runtime access.
`EntityRootHandle` also represents non-owning authored visual roots, so a holder
does not imply permission to destroy its underlying entity. Coordination members
marked `@internal` are declared for engine integrations rather than ordinary game
script entry points.

## Root render shader API

Projects use `API.render.shaders` to discover/read shared engine shaders and project-owned `assets/shaders/*`. The shader catalog and source loader work even before renderer initialization.

```javascript
import { API } from "@northstar/engine";
const catalog=API.render.shaders.catalog();
const sky=API.render.shaders.load("shaders/sky/atmosphere.glsl");
const projectShader=API.render.shaders.source("shaders/water.frag");

// Optional material shader hot reload: a separately compiled SPIR-V asset
// must be available and referenced by an active YMAT material.
const count=API.render.shaders.queueCompiled(
    "shaders/water.frag","shaders/water.spv");
const status=API.render.shaders.poll();
```

The canonical built-in sky shader sources are under `sharedAssets/shaders/sky/` and compiled into native providers from those same files. `queueCompiled` does not compile GLSL/HLSL; it queues provider-native binary reload through existing Shader Reload ABI v1/v2. See `docs/rendering/ENGINE_RENDER_SHADER_API_2026-11-18.md`.

## Root sky API

Sky is a **top-level engine subsystem** (`api/sky/sky.js`), not a renderer-specific service. Projects use the same root API regardless of D3D12 or Vulkan:

```javascript
import { API } from "@northstar/engine";

// A simple and complete world sky, without creating any scene entity.
API.sky.enable();
API.sky.setTimeOfDay(18, 30);
API.sky.setClouds({coverage:0.55,speed:0.02});
API.sky.setSun({intensity:1.2});
API.sky.setMoon({phase:0.5});
API.sky.setStars({density:0.7});

// Advanced options remain in one configuration object:
API.sky.configure({dayLengthSeconds:1800,latitudeDegrees:42});
const sky = API.sky.state();
```

`import { Sky } from "@northstar/engine"` remains an alias to exactly
the same class (`Sky === API.sky`), so existing games keep working.
The underlying `engine.sky` native bridge is part of the engine root and
accepts a configuration object directly. The JavaScript facade validates
settings and wraps native errors. All celestial and cloud state lives in
the same native `SkyEnvironment`; no independent per-project JS clocks.

## The single Engine API and reusable Factory

The engine exposes one import, @northstar/engine. API is an immutable
singleton instance of the EngineAPI class; EngineModuleRegistry is also a
class. Factory creates/acquires instances using the same host-backed
Scene, Prefab, Vehicle, Camera, Character and WeaponController implementations.
The same APIs remain importable by name for backward compatibility. New
Engine.Weapon (also API.Weapon) owns immutable weapon definitions, components
and per-actor inventories; Factory.weapon retains its original controller
contract. See docs/gameplay/ENGINE_WEAPON_API_2026-11-18.md. Project
scripts provide configuration, materials, rigs, scripts, and scene assets; they
must not duplicate collision, weapon ballistics, camera logic or entity creation.

Example (a game script, independent of project layout):

    import { API } from "@northstar/engine";
    const { Factory } = API;
    const existingGate = Factory.existing("Garage Gate", false);
    const crate = Factory.entity({
        name: "Crate", position: {x: 0, y: 2, z: 0}, mass: 10
    });
    const actor = Factory.prefab("prefabs/vehicles/bus.nprefab", {
        position: {x: 5, y: 0, z: 5}
    });
    const vehicle = Factory.vehicle(actor.root.index);
    vehicle.drive({throttle: 0.2, steer: 0, brake: 0});
    vehicle.navigate({x: 300, z: 150, speed: 8, radius: 4});
    const hit = API.collision.traceSphere(
        {x: 0, y: 2, z: 0}, {x: 10, y: 2, z: 0});
    if (API.particles.available("world.dust")) {
        API.particles.emit("world.dust", {
            position: {x: 0, y: 0, z: 0},
            direction: {x: 0, y: 1, z: 0}
        });
    }

Factory.existing acquires an authored entity without spawning a second object.
Factory.prefab uses the existing native prefab reader, parent-before-child
instantiation and transaction rollback. Factory.vehicle returns a non-owning
handle to an existing native vehicle, not another physics vehicle. Factory.camera
and Factory.weapon return controllers; call install() to subscribe them to
the engine lifecycle, or start/update/stop them manually. Factory.create(kind,
descriptor) supports declarative editors. Factory.register("project.kind", fn)
adds an isolated project-specific recipe, returning a disposer; built-in
recipes cannot be overridden in the project registry.

For a player weapon, calling Factory.weapon() preserves the existing Player
input/profile defaults. For an NPC, free object or cinematic weapon, supply a
project-owned profile callback with position (or a holder entity), optionally a
controls callback and an aim callback. The same WeaponController performs
ammunition, fire cadence, collision query, YCD animation, NAC audio, muzzle
VFX, casing ejection and impact. Manual fire() is supported. NPC shots do not
kick the local player's camera by default; opt in via cameraRecoil.

    import { API } from "@northstar/engine";
    const npcGun = API.Factory.weapon({
        profile: () => npcGunDefinition,
        holder: () => npcActor,
        controls: () => ({trigger: npcAI.firing, reload: npcAI.reloading}),
        aim: () => ({
            mode: "sight", eye: npcAI.eye,
            direction: npcAI.lookDirection
        })
    });
    npcGun.install();

The internal Contracts class centralizes basic vector, scalar, index and VFS
validation. It is deliberately not a new physics or ECS implementation.
Camera view controllers use Camera and Input; weapon ballistics use Collision;
weapon muzzle effects use Particles; weapon and casing prefabs use Factory.
All these wrappers delegate to the currently active native provider.

Important native boundaries:
- Generic particle effects require an optional engine.particles provider.
  The existing native muzzle flash is exposed as the weapon.muzzle effect.
  Unavailable providers are reported rather than simulated in JavaScript.
- Collision.traceSphere returns the sphere CENTER at impact, not a world
  surface contact normal. Advanced collision channels require native support.
- Free-weapon barrel mode derives its shot from the native weapon transform,
  not from a guessed player camera or project-specific transform.
- Native Vehicle attach/configureRig is still required before acquiring the
  non-owning Vehicle handle. Rigs remain project-owned .nvehicle assets.

Authored modules:
- core/contracts.js: scalar/vector/VFS validation
- core/factory.js: Factory and EngineAPI class singleton
- core/script.js: Script and PlayerScript lifecycle
- core/sdk.js: immutable EngineModuleRegistry and SDK catalog
- sky/sky.js: root API.sky world sky, clouds, sun, moon, stars, time
- camera/camera.js and camera/controller.js: native camera/view controls
- character/services.js: CharacterService and PlayerService
- scene/scene.js, scene/Entity.js and scene/Prefab.js: scene and handles
- physics/physics.js and physics/collision.js: physics queries
- weapon/weapon.js, weapon/ballistics.js, weapon/effects.js: weapon core
- vehicle/vehicle.js: native vehicle handles
- audio/audio.js: generic WAV/NAC playback
- input/input.js and events/events.js: input and scoped subscriptions
- ui/service.js: UI facade
- session/session.js, player/player.js, particles/particles.js,
  logging/logger.js: session, player, particles and logging services

The authoritative load order is api/manifest.json with domain-relative
source paths. These OOP class files are compiled into one bootstrap and
must never be executed or embedded a second time.

The northstar/bootstrap.js resource is GENERATED from the manifest, not an
independent implementation. Regenerate/verify with
tools/dev/compose_northstar_bootstrap.py --root
engine/northstarcpp/resources/sharedAssets/api [--verify].
The runtime embed tool embeds this exact generated entrypoint.

### Universal sound playback

Audio has no notion of footsteps, firearms, engines, doors or UI sounds.
It accepts a project-owned WAV/NAC path and forwards playback to the
native audio provider. Legacy playWav and playNac remain available.

    import { Audio } from "@northstar/engine";
    Audio.play("audio/ui/confirm.wav");
    Audio.play({asset:"audio/ambience/city.nac",clip:"night",gain:0.65});
    Audio.play("audio/vehicle/motor.nac",{clip:"idle",variation:1});

WAV currently has no provider-level volume/voice parameters, so Audio.play
rejects unsupported WAV options rather than silently ignoring them.

Character-owned contact behavior lives in character/footsteps.js. It emits
the player.footstep event and optionally plays sound through Audio.play.
No sound pack is selected by the engine. A project can supply a sound map
as character.footsteps.sounds (or legacy player.footsteps.sounds), for example:

    footsteps: {
        walkStride: 1.25,
        sounds: {
            metal: {asset:"audio/character/metal.nac",gain:0.8},
            wood: {asset:"audio/character/wood.nac",
                   clips:{walk:"quiet",run:"fast",sprint:"fast"}}
        }
    }

The above values are examples, not engine defaults. An absent map still
allows character contact events without forcing sound playback.

## 1. Quick start: a readable, game-owned HUD

```js
import { UI, Events } from "@northstar/engine";

// This is presentation-only. The project decides what health means.
const hud = UI.createRoot("status");
let health = 100;

Events.on("start", () => {
    hud.group("card", {
        x: 16, y: 16, width: 320, height: 118,
        padding: 12, gap: 4, background: "#15202cdd"
    }, panel => {
        panel.text("heading", "PLAYER STATUS", {
            height: 30, color: "#f2cf67ff", font_scale: 2
        });
        panel.text("value", "HP 100", {height: 28});
        panel.progress("meter", 1, {width: 270, height: 12});
    }).mount();
});

function setHealth(value) {
    health = Math.max(0, Math.min(100, value));
    hud.batch(view => {
        view.setText("value", "HP " + health);
        view.setProgress("meter", health / 100);
    });
}

Events.on("stop", () => hud.dispose());
```

**Why this is simpler:** `group()` scopes all child elements to their
parent. `batch()` sends at most one native UI update, rolls back if its
callback throws, and may contain nested batches. Reapplying identical
values is a no-op. To inspect a live tree, use `hud.snapshot()` and
`hud.has("elementId")`; snapshots are detached copies.

The native API remains generic: `engine.ui.apply({target:"screen",nodes})`.
Nothing in C++ knows about health, missions, progress, inventory, or ads.

### Declarative UI with typed components

Use pure descriptor-producing functions with `UIRoot.render(document)`:

```javascript
import { UI, Events } from "@northstar/engine";

const action = (id, caption, callback) => ({
    id, type: "button", text: caption,
    props: {width: 220, height: 44},
    events: {click: callback}
});
const menu = UI.createRoot("menu");
const show = title => menu.render({
    id: "panel", type: "panel", props: {padding: 12},
    children: [
        {id: "heading", type: "text", text: title},
        action("start", "START", () => startGame())
    ]
}).mount();
Events.on("start", () => show("MAIN MENU"));
Events.on("stop", () => menu.dispose());
```

`render` validates the entire tree before modifying live state. Invalid
declarations do not change the mounted UI, and structurally unchanged
render passes skip native re-submission. Stable IDs retain imperative
event listeners; declarative `events` update with the new document.
`reloadFromAsset` uses the same reconciliation path and preserves
runtime-edited values on retained IDs.

The embedded TypeScript declarations expose `UiDeclaration`, `UiDocument`,
`UiEventName` and `UIRoot.render`. The Qt code editor reads those exact
declarations for autocomplete. Use `Ctrl+Space` or type `menu.re`
after `const menu = UI.createRoot(...)` to see `menu.render`.
This is type-informed, local-editor completion rather than a full TS
language-server implementation.

### UI lifecycle and operations

| Operation | Effect |
| --- | --- |
| `UI.createRoot("hud")` | Allocate a script-owned layer |
| `root.group("panel", props, build)` | Create a panel with scoped children |
| `root.panel/text/button/image/input(...)` | Create generic elements |
| `root.progress(id, fraction, props)` | Compose a visual progress bar |
| `root.set(id, props)` | Update only changed properties |
| `root.setText(id, text)` | Update a text element |
| `root.setProgress(id, fraction)` | Set fraction 0..1 |
| `root.batch(fn)` | Atomic, coalesced batch; supports nesting |
| `root.has(id)`, `root.snapshot()` | Inspect a script-owned UI tree |
| `root.mount()`, `root.unmount()` | Publish or remove a layer |
| `root.remove(id)`, `root.clear()`, `root.dispose()` | Remove children, reset, release |
| `UI.hasLayer(name)` | Check if a layer is currently registered |
| `UI.clear()` | Clear all script-managed layers |

Colors use `#RRGGBBAA`. UI property values are strings, booleans or
finite numbers. Duplicate element identifiers, invalid parents, excessive
node counts and malformed values throw descriptive errors before the
renderer is asked to draw anything.

**Supported scope:** screen-space UI. A button element is a visual
primitive, not a guarantee of interactive click routing. Images depend on
the selected UI provider's resource support. World-space UI on a model
requires a separate render-to-texture/material-attachment contract.

## 2. Scene: safe object lookup and ownership

```js
import { Scene, Player } from "@northstar/engine";

// These throw clear messages when a required entity is missing.
const switchEntity = Scene.requireByName("Entrance Switch");
const entityAtIndex = Scene.require(12);

// Soft lookups remain available for optional objects.
const maybeBeacon = Scene.findByName("Beacon");
const controlledPawn = Player.requirePawn(); // native possession, not player=true
if (Player.hasPawn) {
    // Player.index is the native controlled scene index.
}
```

`Scene.findPawn()` resolves the entity possessed by the native
`PlayerController`. `Scene.findPlayer()` is a compatibility alias, not a
serialized player boolean. `Scene.spawn()` returns a typed `Entity`
handle supporting `setPosition()`, `setRotation()`, `applyImpulse()`
and `destroy()`.

For a full hierarchy, `Prefab.instantiate(path, {position})` performs
dependency validation before native creation and rolls back objects on
failure. For custom physics, the Jolt provider owns the actual motor,
collider and simulation.

## 3. Input: avoid duplicate per-frame logic

```js
import { Input, Keys, GamepadButtons } from "@northstar/engine";

const use = Input.createAction(Keys.E, GamepadButtons.Interact);

function update() {
    const gamepad = Input.firstGamepad(); // sample once per update
    if (use.pressed(gamepad)) {
        // One event per key press, not every held frame.
    }
    const x = Input.axis(Keys.D, Keys.A, gamepad?.leftX ?? 0,
        GamepadButtons.DPadRight, GamepadButtons.DPadLeft, gamepad);
    const y = Input.axis(Keys.W, Keys.S, gamepad?.leftY ?? 0,
        GamepadButtons.DPadUp, GamepadButtons.DPadDown, gamepad);
    const move = Input.normalized2D(x, y);
    // Move using player script policies; physics remains provider-owned.
}
```

`Input.normalized2D` preserves small analogue values but clamps the
diagonal magnitude to one. It throws if either component is non-finite.

## 4. Script lifecycle

```js
import { PlayerScript, Events } from "@northstar/engine";

class BeaconSystem extends PlayerScript {
    #scope = null;

    start() {
        if (!this.active) return;
        this.#scope = Events.scope();
        this.#scope.on("player.footstep", event => {
            // Example only: decide what to do in project code.
        });
    }

    update(dt) {
        if (!this.playing) return;
    }

    stop() {
        this.#scope?.dispose();
        this.#scope = null;
    }
}
new BeaconSystem().install();
```

`Script` handles start/update/stop event subscriptions;
`PlayerScript` adds native Pawn/paused/config access. Explicit
`uninstall()` removes owned subscriptions. `Events.scope()` manages
project subscriptions without creating a second event bus.

## Character motion events

Endorphin uses the same post-physics events for the possessed Pawn and
engine AI Pawns. Subscribe with `Character.on(action, handler)` or
`Events.scope().on("character." + action, handler)`. An event includes
the stable `pawn` entity ID, `source`, world-space `velocity`, current and
previous motion states, and contact data such as `impactSpeed` and
`fallDistance`. The `"action"` subscription receives all character events
with an `action` field.

| Action | When the engine emits it |
| --- | --- |
| `jump`, `apex`, `fall` | The Pawn leaves support while rising, reaches the top of its arc, or starts falling. |
| `land` | The Pawn regains support. Impact speed is in m/s and fall distance is in metres. |
| `obstacle` | The motor requests travel, forward motion drops or stays near zero, and a physics sweep confirms a blocking surface. |
| `move.start`, `move.stop`, `state.changed` | Measured movement starts or stops, or the physics motion state changes. |

The shared character scripts choose clips using the prefab's animation
catalog and `States` mappings. Configure `landingSoft`, `landingMedium`,
`landingHard`, and `obstacleBrace` to provide rig-specific reactions.
Custom presentation scripts can subscribe directly and use
`Scene.playAnimation` on the matching visual entity. For example, subscribe
an existing character visual to confirmed obstacle contacts while its script
is active.

```js
import {Character, Scene} from "@northstar/engine";

const unsubscribe = Character.on("obstacle", event => {
    if (event.pawn === pawnId && visual.alive)
        Scene.playAnimation(visual.index, braceClipReference);
});
// Call unsubscribe() when the presentation is destroyed.
```

The shared player visual aims the head and neck toward the camera while
the body follows travel. An authored character can opt out with
`headLook: false`. A project can steer other skeletal actors with
`Scene.setLookDirection(index, direction, weight)`. Pass a world-space
direction vector or pass `null` to release the pose.

## 5. Discoverability

The authoritative declarations for code completion and diagnostics are
`types/northstar-engine.d.ts`. The `input/Keys.js` and
`input/GamepadButtons.js` values are mirrored through
`tools/dev/generate_input_typings.py`; changes to those constants should
be followed by the generator and its `--check` test.

All root scripts are **project-agnostic**. The UI root (`scripts/ui/UI.js`) and Character base (`scripts/character/Character.js`) are sealed engine infrastructure. Player, Camera and other gameplay policy roots remain overrideable via the project VFS. Projects customize interfaces by composing `UI.createRoot()` instances, not replacing the built-in UI class.

## 6. Verification

From the NorthStarCpp root directory:

```powershell
python tools/dev/generate_wardrobe_catalog.py --root engine/northstarcpp/resources/sharedAssets/api --verify
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
node tools/dev/audit_engine_api_contracts.cjs
node tests/engine_api_event_timer_regression.cjs
node tests/engine_api_script_lifetime_smoke.cjs
node tests/engine_api_factory_ownership_smoke.cjs
node tests/weapon_profile_validation_smoke.cjs
node tests/engine_api_contract_freshness_smoke.cjs
node tests/engine_api_contract_scanner_smoke.cjs
python tests/test_wardrobe_catalog_emitter.py -v
node tests/engine_api_lifecycle_smoke.cjs
node tests/embedded_api_usability_smoke.cjs
node tests/engine_api_factory_smoke.cjs
node tests/ui_root_script_smoke.cjs
node tests/ui_generic_document_smoke.cjs
node tests/shared_root_scripts_oop_smoke.cjs
node tests/prefab_root_oop_smoke.cjs
python tools/dev/generate_input_typings.py --check
```

The contract audit first checks that the generated bootstrap matches its ordered
manifest sources. Regenerate after editing a module; editing only the generated
file is also rejected. The CMake SDK gates include the four lifecycle, factory
ownership and source-freshness regressions above.

For strict constructor-option and return-type checks, run:

```powershell
npm.cmd exec --yes --package=typescript@5.7.3 -- tsc --strict --noEmit --target ES2022 --moduleResolution node --lib ES2022 engine/northstarcpp/resources/sharedAssets/api/types/northstar-engine.d.ts tests/engine_api_factory_types_smoke.ts tests/engine_api_helper_types_smoke.ts
```

The focused `northstarcpp_embedded_engine_api_smoke` build target verifies that
the compiled resource catalog matches the authored SDK bytes. Rebuild the player
to ship changed embedded scripts in the game executable.

Use the CMake target `northstarcpp_player` and the
`northstarcpp_embedded_engine_api` CTest to verify the generated
read-only catalog is present in the actual native runtime.

The contract audit reads executable JavaScript references, active native binding
sources and TypeScript members. Diagnostic text and type-only helpers are not
runtime calls or named value exports. Optional extension contracts remain a
separate category; unknown calls, incorrect native namespaces and missing guards
fail verification.

Run the native dispatcher and isolated Player integration gates with:

```powershell
cmake --build out/build --target northstarcpp_engine_api_native_runtime_smoke northstarcpp_player
ctest --test-dir out/build -R "^northstarcpp_(engine_api_native_runtime|player_sdk_three_layer_runtime)$" --output-on-failure
```

The native regression uses real V8 and the embedded SDK to check discovery,
binding changes, service overrides, events, timers, script ownership and reset.
The Player gate creates its own temporary scene and scripts, queries real Jolt
collision and Flecs state, and verifies startup/stop cleanup. It uses bounded
synthetic SDK updates without a game window; visual rendering and frame pacing
are covered by the renderer's separate tests.


## World pickups

PickupSystem keeps pickup definitions, placement IDs and reward records separate.
Place an item at a scene coordinate or pass the position of an authored marker.
A VFS model or prefab can supply its visual.

```js
import {PickupInventory, PickupSystem} from "@northstar/engine";

const backpack = new PickupInventory({slots: 12, stackLimit: 20});
const pickups = new PickupSystem({inventory: backpack}).install();

pickups.define("battery.pack", {
    name: "Battery pack",
    mode: "interact",
    radius: 1.6,
    respawnSeconds: 30,
    reward: {id: "battery", count: 2},
});
pickups.place("workshop.counter.batteries", "battery.pack", {x: 20, y: 1, z: 12});
```

The default touch mode collects within the radius. Interact mode uses E or the
gamepad interaction button. Set interactKey to null and call interact() from a
custom input or UI binding. Pickups check line of sight by default. Their visuals
stream around the current collector and are released when its scene stops.

Item rewards enter the supplied inventory only when the whole stack fits.
For other reward kinds, supply grant(reward, event). Return true after applying
the reward synchronously, or false to leave the pickup available. Gameplay can
subscribe to pickup.collected and pickup.respawned. A respawnSeconds value of
zero makes a placement collectible once for the lifetime of that system.

## Universal firearm casing ejection (NorthStar WeaponController)

Every accepted firearm shot goes through the root `WeaponController` and
`WeaponEffects.fire()` path. On a supported dynamic-body physics provider,
the standard effect spawns one persistent physical casing and applies a
weapon-frame impulse. Bounce sounds follow actual rigid-body contacts.

`WeaponProfile.ejectionLocal` is optional. If omitted, the core SDK derives
a chamber position from `muzzleLocal` and `barrelAxisLocal` in gun-local
coordinates. A precisely authored `ejectionLocal` always takes precedence.
`casingType` selects the pistol/rifle shell prefab, defaulting to pistol.
`casingPrefab` can select a project-authored `prefabs/weapon/*.nprefab`.
No project-specific shot script is needed for shell creation.

Example weapon data: `muzzleLocal:{x:0,y:0.075,z:0.24}, casingType:"pistol", shellImpulse:1`.

Set `emitCasing:false` explicitly for caseless, energy or launcher weapons.
`WeaponEffects.stats()` exposes `casingsSpawned` and `casingFailures`.
Physics/shell failures emit warnings; optional audio/material failures
must not cancel physical eject impulse.

Regression tests: `tests/weapon_universal_casing_smoke.cjs` and
`tests/weapon_controller_universal_casing_smoke.cjs`.
Because SDK is compiled into Player, run the module composer and rebuild
`northstarcpp_player` after changing shared JavaScript sources.
