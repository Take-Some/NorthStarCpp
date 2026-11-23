# NorthStarCpp vs GTA V / RAGE — Evidence-Based Architecture Gap Matrix
Date: 2026-11-20
Source: `C:\Games\gta v source code\GTAV Source`
Target: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Method: read-only directory inventory and selective interface/header inspection; source-file name inventory; comparison with current NorthStar source and its CMake targets; prior NorthStar Core Math tests. **Not** full source-code functional equivalence, end-to-end profiling, or Rockstar build verification.

## Executive conclusion

NorthStar already has functioning native subsystems rather than a blank engine. The primary gaps relative to the architectural **patterns** visible in RAGE are:

1. **one authoritative spatial and identity vocabulary across runtime**, instead of parallel world/math conventions;
2. **integrated, budgeted resource lifecycle** from VFS/IO to decoded assets, GPU residency, physics and world cell activation;
3. **explicit simulation/frame task dependency graph**, rather than relying only on a small independent background priority queue;
4. **globally coherent scene/archetype/streaming identity** through editor, play, save/load and script;
5. **asynchronous hierarchical navigation and AI scheduling** for world scale;
6. **cross-provider correctness QA** (physics, render, animation, streaming) with measured performance.

RAGE is not a recipe for a full copy. Its directory structure and some headers confirm subsystem boundaries and APIs, not functional superiority in every feature; the NorthStar gap assertions below cite NorthStar implementation scope.

## Architecture layers observed in GTA V snapshot

- `src/dev_ng/rage/base/src/{math,vector,vectormath,system,paging,spatialdata,physics,grcore,diag}`
- `src/dev_ng/rage/framework/src/{entity,streaming,fwscene,fwanimation,fwvehicleai,fwscript,fwrenderer,memory}`
- `src/dev_ng/rage/suite/src/{crmotiontree,crposedb,gpuptfx,fragment,cloth,telemetry}`
- `src/dev_ng/game/{ai,pathserver,task,scene,animation,physics,renderer,Vehicles,vehicleAi,SaveLoad,network}`
- Tooling: `src/dev_ng/projgen`, `tools_ng`, dedicated project generation and QA.

Concrete reference evidence: RAGE `streaming/streamingengine.h` declares resource allocation, request, memory and diagnostic boundaries; `entity/archetypemanager.h` distinguishes model identity from streaming identity; `game/pathserver/PathServer.h` describes queued requests handled by a separate path thread; GTA `SaveLoad` contains separate version/migration and data categories. These are observations from the local snapshot, not copied designs.

Existing `RAGE-Feasibility/ASSESSMENT.md` notes this GTA source snapshot has unresolved toolchain dependencies, missing resources and unknown rights. Do **not** merge this proprietary code into NorthStar or publish it. Independently implement desired interfaces.

## NorthStar actual scope — evidence and recommended work

| Priority | Capability | Observed NorthStar evidence | Assessment | Needed to close the gap |
| --- | --- | --- | --- | --- |
| **P0** | Canonical types, math, coordinates, IDs | `modules/api/include/northstarcpp/core/{types,math,world_space,world_origin}.hpp`; **also** `world_foundation.hpp` defines `world::Vec3f`, `world::Vec3d`, `world::FloatingOrigin` | **Implemented but overlapping contracts** | Use canonical math types across world; replace duplicate coordinate algorithms with adapters, preserve serialization ABI; ensure one authoritative origin epoch and tested fixed-tick rebase |
| **P0** | Physics/avatar stability | `physics/jolt`, `physics/bullet`, PhysicsScene, collision contracts and vehicle occupancy | **Present; regression open** | Fix full physics smoke Pawn/stationary-wall stop (previous observed x=1.178859 vs expected ≈1); test moving support passenger transforms, interpolation, floor collision; no tolerance inflation |
| **P0** | IO/Asset streaming → GPU/physics residency | `host/asset_streaming.cpp`, `host/gpu_asset_residency.cpp`, `api/gpu_asset_residency.hpp`, `host/scene_nef8_chunked.cpp`, `SceneWorld` | **Multiple real components; no verified holistic lifecycle** | Unify resource ID/owner, priority, cancellation, memory budgets, state changes, fence retirement, cell unload, object and collision readiness; verify with moving-camera load tests and graph traces |
| **P0** | Runtime scheduling/ownership | `api/task_scheduler.hpp` provides a bounded priority worker queue; render graph and simulation systems exist | **Partial** | Add explicit read/write dependencies, fixed-tick barriers, per-frame budgets, cancellation, deterministic ordering where needed, ownership assertions, per-phase CPU/GPU traces; do not create an unrelated scheduler |
| **P0** | Runtime data boundary / V8 public contract | `sharedAssets/api` has provider facades and `types/northstar-engine.d.ts`; existing native providers | **Partial integration** | Make service APIs authoritative for gameplay and editor; validate all JS spatial inputs, exact ID/revision encoding, versioned permissions and failure semantics; forbid native-provider bypass in mods |
| **P1** | World partition / spatial hierarchy | `SceneWorld`, `scene_sectors`, `scene_nef8_chunked`, `SceneSpatialIndex`, HLOD and terrain chunk code | **Present but large-world acceptance pending** | Streaming cell index, visibility and asset/physics residency with precise origin consistency, full-camera motion tests, zero-fragmentation loading, HLOD/occlusion evidence |
| **P1** | ECS archetypes / prefab composition / identity | `modules/ecs/flecs`, scene component registry, `editor_prefab*.cpp` | **Present; lifecycle/version rules to audit** | Stable archetype/type IDs, overridden prefab components, deterministic serialization, undo/redo, streaming re-instantiation and script schema reflection. Do not duplicate Flecs functionality |
| **P1** | Hierarchical navigation and behavior | `api/navigation_navmesh.hpp`: physics-rasterized local lattice/A*, bounded `max_side`; `navigation_crowd.hpp` and `ai_controller.hpp` | **Local planner present, large-world coverage not demonstrated** | Async nav requests with handles, multi-sector hierarchical navmesh, dynamic obstacle updates, avoidance, per-NPC CPU budgets and level transitions; retain existing physics query adapter |
| **P1** | Animation graph / IK / clips | `animation_graph_runtime.cpp`, `skeletal_animation.cpp`, `posture_ik.cpp`, `skeleton_ik.cpp` | **Present; cross-system coherence needed** | Reliable root-motion/physics sync, additive upper/lower-body masks, attachment frame invariants, pose-cache/LOD, seek/replay and editor debug; preserve existing skeleton ABI |
| **P1** | Savegame / world-state persistence | `host/save_game.cpp`: atomic per-project `.nsave` JSON with size/checksum/slot validation | **Save infrastructure present, coordinated state migration not established** | Versioned component serialization, stable entity references, schema migration, safe restore of ECS/Physics/AI/World/Mods and streaming residency, corruption recovery |
| **P1** | D3D12/Vulkan renderer parity | `modules/render/d3d12`, `modules/render/vulkan`, shared render graph, shader material paths, Core Math bridge | **Both renderers compile; visual equivalence not established** | Golden images / GPU capture and per-feature parity (CSM, GBuffer, lighting, skinning, postFX, clip-depth, transparent VFX) and GPU timings |
| **P1** | GPU VFX | `modules/render/shared/vfx_particles_*.{comp,hlsl}` and VFX APIs | **Shaders and services exist; production frame integration to prove** | GPU particle state lifecycle, ExecuteIndirect/vkCmdDrawIndirect, depth collisions, transparent sorting/soft particles, emitter editor and perf |
| **P1** | Diagnostics and QA | Scene cost profiler, `frame_profiler.hpp`, GPU frame diagnostics, many smoke tests | **Fragmented metrics** | Uniform event model, structured logs, memory/stream/job timelines, scenario baselines, p95/p99 frame times, hardware CI; fail builds on API bypass |
| **P2** | Replay/deterministic simulation | Some history and animation/temporal systems; no direct gameplay replay module identified by targeted filename/target scan | **Unverified/likely gap** | Replay inputs/events with versioned snapshots, deterministic or bounded-divergence tick behavior, capture/seek/desync diagnosis |
| **P2** | Networking | Historical `modules/core/northstarcpp/network` files exist; active runtime target integration not established | **Do not claim absent or complete** | Only if multiplayer becomes a product goal: replication schemas, interest management, rollback/prediction, security and bandwidth QA |
| **P2** | Cloth, fracture, advanced procedural world | GTA has separate cloth/fragment and sophisticated game-specific subsystems; NorthStar has selected VFX, collision and world implementations | **Optional, genre-dependent** | Prioritize only after the FPS vertical slice is stable; provider-specific solution behind a shared API |

### Important caveat about dormant code

NorthStar has a large `modules/core/northstarcpp` subtree containing `tasks_*`, `memory_*`, `network_*`, editor and particle sources. A filename scan counted 3,526 .h/.hpp/.cpp entries under all `modules` (excluding backups). **These are not automatically live functionality.** The checked `engine/northstarcpp/CMakeLists.txt` did not directly reference `modules/core/northstarcpp`; before relying on any such code, establish actual build target and call graph. Avoid consolidating legacy code into production solely because it exists in the workspace.

## Recommended ownership graph (independent NorthStar design)

```text
core: types/math/units/origin/ids, memory, tasks, diagnostics
       ↓
services: VFS, AssetStore, AssetResidency, Scene/World, ECS, Physics,
          Animation, Navigation, RenderGraph, Audio, Save, Script Host
       ↓
provider adapters: Jolt / Flecs / D3D12 / Vulkan / V8 / CEF
       ↓
public engine API: gameplay, editor, mods; versioned and capability-gated
       ↓
NorthStar game/projects: KaylaNightCity, characters, weapons, vehicles
```

**Do not invert service dependencies:** only Physics owns Jolt conversion, only Render providers own GPU representation, only ScriptHost owns native-V8 encoding, and only the scene runtime owns origin revisions and stable world IDs. Avoid a universal monolithic service locator or all modules reaching raw engine internals.

## Most important implementation sequence

### Stage 0 — correctness before optimization
- Resolve the existing Pawn/wall physics smoke failure and confirm baseline.
- Consolidate duplicate `world::Vec3d/Vec3f/FloatingOrigin` *without* breaking world foundation ABI.
- Add one authoritative origin and fixed-step coordinated rebase with SceneWorld/ECS/Jolt/render/animation.
- Add canonical ID/units/space conversion tests including large world coords, NaN and GPU matrix parity.

### Stage 1 — world-scale engine core
- A single asset ownership/residency coordinator: VFS → IO → decode → staged GPU/Physics upload → resident → fence-safe eviction.
- Dependency-aware job graph with budgets and diagnostics: separate data jobs and simulation/render jobs.
- One immutable per-frame scene state / snapshot with origin epoch, generation, visibility and asset handles.

### Stage 2 — functional open world
- Hierarchical navigation with asynchronous path requests and crowd avoidance.
- Archetype/prefab runtime identity and versioned save/load for a streamed world.
- Character/vehicle moving-base/animation/IK cross-system regression scenarios.

### Stage 3 — quality and product readiness
- GPU-equivalent validation D3D12/Vulkan, VFX and materials, stress scene, p95/p99.
- Content build pipeline with dependency manifest, deterministic derived-data cache.
- Editor/Player/mod runtime API parity, isolated failure handling, clean CI and release packaging.
- Replay or networking only if needed by the intended game.

## Objective acceptance criteria (not yet measured)

| Gate | Definition |
| --- | --- |
| Stable fixed-tick and origin rebase | Same actor relative-to-carrier transform and no teleport before/after origin shift; simulation snapshots share epoch |
| Streaming | CPU frame never blocks on disk/decode; workload respects per-frame upload/memory budgets; no GPU memory use-after-free |
| Provider parity | Identical authored scene and camera; image metrics and depth/shadow tolerances defined; corresponding resources share coordinate semantics |
| AI scalability | Path tasks bounded and cancellable across cell boundaries; movement obstacle avoidance verified on moving actors |
| Data stability | Old NEF8 scenes and saves migrate with stable IDs; corrupted payloads fail gracefully |
| Runtime API ownership | Native provider APIs unreachable from untrusted scripts/mods; editor uses the same service layer |
| Performance | Capture median/p95/p99 CPU and GPU times and GPU/CPU memory; no FPS claims without same-scene A/B test |

## Legal provenance
Source inspection only. This report contains original comparison, architecture recommendations and file paths; no Rockstar code. The previously produced RAGE-Feasibility GCC probe contains isolated proprietary source copies and must remain private absent rights. GTA source tree is not modified or published. No changes to game binaries, NorthStar runtime libraries, or release distribution are performed by this audit.
