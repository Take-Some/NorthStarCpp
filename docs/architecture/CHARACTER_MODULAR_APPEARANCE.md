# NorthStar Engine — Native Modular Character Appearance (0.8.0-alpha)

## Ownership

This feature is a native engine subsystem, **not** part of Living Roads or
Cyberpunk 2077 game logic. It accepts any VFS-accessible native skeletal YDD
from `characters/`, `assets/` or `models/` whose imported YMT bind skeleton
is compatible. Imported CP2077 crowd resources are only QA fixtures.

## API

The public `@northstar/engine` script facade is:

```js
import { Character } from "@northstar/engine";

// live scene index of an existing skinned-YDD actor:
const index = actor.root.index;

// A new outfit section is assembled asynchronously into the SAME entity.
// The base entity, its ID, current YCD and animation graph are not recreated.
Character.appearance.equip(
    index, "UpperBody",
    "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd"
);
Character.appearance.equip(
    index, "Hair",
    "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd"
);
const activeHairSource = Character.appearance.slot(index, "Hair");
Character.appearance.unequip(index, "Hair"); // Explicitly hide this slot.
Character.appearance.reset(index); // Restore original complete base YDD.
```

The six canonical slots are:
`Head`, `Hair`, `UpperBody`, `LowerBody`, `Footwear`, `Accessories`.

`equip(index, slot, model, section?)` optionally picks one named section.
Without a section name the engine chooses all sections using source anatomical
names (`head/face/neck`, `hair`, `upper/outfit/vest/shirt`,
`legwear/jeans/pants`, `footwear/boots`, `accessory`, etc.).
Parts not being changed inherit the original scene YDD. Accessories are empty
until equipped.

The companion native backend is also callable as the capability
`engine.character.appearance`, with methods `equip`, `unequip`,
`slot`, `reset`. All calls pass through the active ScriptRuntime and
respect script owner/entity lifetime. The native API validates safe VFS
paths and per-slot names. Non-native `.obj`, rigless `.ydd` and skinned YDD
with incompatible bind skeletons cannot enter a renderable composite.

## Runtime architecture

1. `CharacterAppearanceRegistry` is owned by the runtime host (before
   renderer creation) and shared with Viewport. It records immutable,
   content-hashed appearance snapshots under
   `characters/_appearance/composite_<hash>.ydd`. Calls during script
   `start()` are accepted and applied at the first renderer mount.
   Destroying an NPC or changing scenes clears its appearance state.
2. The asynchronous `NativeModelPreloader` recognizes that virtual VFS
   namespace and loads real, safe source YDDs through the mounted AssetStore.
   The files are never required to exist on disk under the virtual name.
3. The native compositor merges selected mesh ranges, UVs, joint weights
   (up to eight), YMAT material bindings, section topology and bounds into
   one skinned `NativeModelResource`.
4. Rig compatibility checks **actual bind pose** and presentation basis,
   not literal YMT sidecar filenames; multiple character models may have
   separate YMT files that encode an identical native 71-joint skeleton.
5. The existing viewport D3D11/D3D12/Vulkan CPU/GPU skinning path consumes
   the composite. It keeps the ECS/Scene entity ID unchanged and retains
   current pose, YCD time, AnimationGraph and IK state on *compatible*
   swaps. Different rigs force a safe reinitialization.
6. Streaming residency includes the active virtual appearance key, avoiding
   continuous re-decode and evict/reload loops.

No project-specific "cloth swap" script, GTA/CP77-specific identifiers or
engine-specific game resource paths are hard-coded into the native subsystem.

## Source files

- `modules/api/include/northstarcpp/character_appearance.hpp`
- `modules/host/character_appearance.cpp`
- `modules/viewport/viewport.cpp`
- `modules/viewport/viewport_draw.cpp`
- `modules/viewport/viewport_state.inc`
- `modules/editor/window_script_appearance_bindings.inc`
- `resources/sharedAssets/api/character/services.js`
- `resources/sharedAssets/api/scene/scene.js`
- `resources/sharedAssets/api/types/northstar-engine.d.ts`

## Regression gates

- `ctest --test-dir out/build -R ^northstarcpp_character_appearance$ --output-on-failure`:
  creates two source-backed CP77 YDDs with identical real 71-joint rig;
  physically composes a model with five skinned sections; validates model
  merge, source blend weights, section counts, invalid paths, and mismatch
  rejection.
- `node tests/character_appearance_api_smoke.cjs`: six typed public slots,
  native call delegation and invalid path/slot validation.
- Live Player/V8 fixture: `out/qa/appearance_engine_20261122/fixture`;
  `out/qa/appearance_engine_20261122/fixture_runtime.log` records
  `NATIVE_APPEARANCE_EQUIPPED` after equipping Hair and UpperBody on a
  native runtime prefab without changing its index. Process exit 0.
  This validates early ScriptRuntime binding and ownership checks, but
  **not** GPU pixel fidelity.
- `node tests/vehicle_systems_script_smoke.cjs`: existing game/vehicle logic.
- `Projects/VehicleSystemsTest/verify.cmd`: checks imported variations and
  native Player prefab initialization (not an outfit-swap GPU visual test).

## Outstanding before production acceptance

- Hardware pixel/skin visual confirmation (GPU capture of a *live changing*
  outfit during one animation, with no T-pose flash or character replacement).
- Stress testing with hundreds of independently customized characters,
  dynamic GPU memory pressure and source-asset evictions.
- Persistence of appearance selections through save/load and replication.
- Clothing fit/collider changes, cloth and hair physics, facial morphs and
  alternative hairstyle mesh import. This API changes visuals, **not** the
  Jolt collision capsule or navmesh.
- An Editor UI for per-slot inspection and undo/redo. Public runtime API works
  independently of that UI.
- Character variant source import is local/private and carries original-game
  copyrights. Do not redistribute proprietary source assets or bundles.

Current version remains `0.8.0-alpha` until a full game/renderer QA pass.
