# NorthStarCpp engine SDK class sources

The **authoritative source tree** is engine/northstarcpp/resources/sharedAssets/api.

Each subsystem has its own directory, and the protected V8 entrypoint is built
from the ordered class sources listed in api/manifest.json.
The list is ordered by lexical initialization dependencies, never by
filename prefix or directory traversal order.

- core: EngineAPI, Factory, Script, Contracts, NorthStarSDK
- audio: universal Audio playback only (WAV/NAC)
- camera: Camera, CameraViewController
- character: CharacterService, PlayerService and character-authored behavior
- scene: Scene, Entity, Prefab
- physics: Physics and Collision
- weapon: Weapon definitions and ammo registry, WeaponInventory, WeaponProjectiles, WeaponReplication, WeaponController, WeaponBallistics and WeaponEffects
- vehicle: Vehicle and VehicleHandle
- navigation: Navigation facade over the native NavMesh/Jolt AI motor; no JavaScript pathfinder
- ui: UI is the sole public document adapter; ui/materials.js implements a private
  GPU shader-material binding helper behind UI.bindShaderMaterials()

Engine.Weapon is the canonical registry/inventory subsystem; legacy Factory.weapon
continues to construct the existing WeaponController. The inventory delegates
all shots, scene attachment, animation and provider effects to that controller.
See docs/gameplay/ENGINE_WEAPON_API_2026-11-18.md.
- input, events, ui, session, player, particles, logging: domain services

The generated northstar/bootstrap.js is a single V8 lexical unit, not an
additional authored implementation. The native resource embedder excludes
manifest-selected class source files by exact path so they are not loaded
a second time. Other standalone default gameplay root scripts remain
separate resources and keep their own lifecycle.

Run:

    python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
    node tests/engine_api_modularity_smoke.cjs
    node tests/engine_api_oop_smoke.cjs
    node tests/engine_api_layout_smoke.cjs
    node tests/engine_api_lifecycle_smoke.cjs
    node tests/engine_api_event_timer_regression.cjs
    node tests/engine_api_script_lifetime_smoke.cjs
    node tests/engine_api_factory_ownership_smoke.cjs
    node tests/weapon_profile_validation_smoke.cjs
    node tests/engine_api_contract_freshness_smoke.cjs
    node tests/engine_api_contract_scanner_smoke.cjs
    node tools/dev/audit_engine_api_contracts.cjs

Public imports remain @northstar/engine. API is the immutable EngineAPI
singleton (API.scene is the canonical Scene facade; API.entity remains an alias),
Factory is the one canonical creation service, and the
EngineModuleRegistry is a class-owned immutable catalog. The native
providers remain authoritative for ECS, physics, audio, cameras and rendering.

Weapon profile validation is shared by initial equip and live stat updates in
weapon/profile_validation.js. WeaponController retains ownership of weapon state,
firing, reloads, attachments and lifecycle. The helper adds no public API export.

## Generated wardrobe catalog

The cooked source data is sharedAssets/characters/wardrobe/repository.json.
tools/dev/generate_wardrobe_catalog.py owns its SDK representation: one catalog
object followed by ordered array-data fragments selected in manifest.json.
The asset cooker delegates to this same emitter. Each generated source stays
below 24 KiB, including CRLF checkouts, within the unchanged 32 KiB SDK gate.
Entry contents, object fields and array order are preserved.

After changing cooked data, run the emitter and then the ordinary bootstrap
composer. The emitter's --verify mode rejects stale data or manifest fragments.
Edit the canonical data or cooker; individual generated fragments are disposable
outputs of that one source. tests/test_wardrobe_catalog_emitter.py checks exact
roundtrips, size limits, deterministic output and ownership-safe regeneration.

## Native-provider ownership rule

Each native namespace has exactly one public adapter. Higher-level classes,
standalone root scripts and game projects call the adapters, not `engine.*`.

- `Scene` owns native scene objects, transforms and prefab VFS reads;
  `Entity`, `Prefab` and `Character` delegate through `Scene`.
- `Physics` owns native Jolt queries, impulses and the contact drain.
- `Events` owns native event subscriptions; `Time` and `WeaponEffects`
  use its capability probe and subscription API.
- `Assets` owns native animation XML reads; `CharacterService` owns the
  native character visual provider, while character controllers use both facades.
- `UI` owns the native viewport/document API, including `UI.viewportSize()`.
- `Navigation` owns `engine.ai.navigation`, without a JS pathfinding fallback.
- `core/capabilities.js` is the **read-only** native capability inspector.
  It owns the native route table and queries the host-reserved scripting
  hasMethod intrinsic. Invocation and discovery share the host's resolver;
  dynamic V8 proxy functions are not availability evidence. Optional facade
  guards delegate here instead of repeating native method probes.

`northstar/bootstrap.js` is generated, **not** another implementation.

Architecture gate:

    node tests/engine_api_adapter_boundaries_smoke.cjs
    node tests/engine_api_navigation_smoke.cjs

The gate examines source-level native access and its explicit owner map.
It is a static safeguard, not proof of native ABI parity, concurrency safety,
large-world spatial-index performance or full-GPU production readiness.

## Contract and native runtime verification

tools/dev/engine_api_contract_scanner.cjs owns lexical JavaScript/TypeScript
readers used by the contract audit. The audit follows the Player's compiled
binding roots and reachable native include fragments. It distinguishes bound
methods from guarded optional extensions; a missing native call or a mismatched
optional guard fails the audit. Comments, strings and qualified namespace labels
cannot satisfy a binding.

Type-only prefab and VFX helper interfaces describe returned/nested values, not
additional runtime exports. The helper and Factory type fixtures are compiled
together in strict mode. Engine-only coordination members carry @internal.

The northstarcpp_engine_api_native_runtime CTest runs the embedded SDK through
real V8 and the C++ host dispatcher. The northstarcpp_player_sdk_three_layer_runtime
CTest owns a disposable project fixture and checks real Player/Jolt/Flecs
integration, including truthful unavailable capabilities and script cleanup.
Neither gate depends on an external developer game project.
