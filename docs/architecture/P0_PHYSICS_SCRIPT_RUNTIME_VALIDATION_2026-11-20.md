# NorthStarCpp — P0 Physics and V8 Spatial Runtime Validation
Date: 2026-11-20
Workspace: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`

## Scope and outcome
Executed an incremental P0 migration without replacing the native provider APIs, engine runtime, release binary or user's concurrent source edits.

1. **Jolt Pawn/static obstacle contact**: `modules/physics/jolt/jolt.cpp` now performs a bounded, static-solid-only shape sweep for the possessed Pawn's desired horizontal motor velocity before the Jolt fixed step. The sweep uses the body's half extent, a small safety margin and a probe elevated above the ground patch so the infinite floor does not falsely stop walking. This avoids the old persistent penetration equilibrium (prior Player x=1.178859 against the wall x=2) caused by continuously forcing speed into a static collider. The motor does **not** teleport the Pawn or override Jolt's solver. Dynamic boxes and moving kinematic carriers continue through physical collision response.
2. **Physics regression test correctness**: `tests/physics_smoke.cpp` now measures diagonal-distance expectation from the actual versioned CharacterMotor authored by QA fixtures (rather than the older fixed-speed constant); supplies an initialized velocity vector to SceneWorld; and verifies kinematic static relocation after the next physics tick, rather than assuming immediate teleportation. The original collision tolerance was not widened. Additional collision diagnostics print the observed x, static-sweep result and contact events on failures.
3. **Single native JavaScript coordinate adapter**: `modules/editor/window_runtime_script_contracts.hpp/.cpp` introduces `script_local_position(args,offset,purpose)`, parsing finite numeric coordinates and bounds checking through `math::WorldPosition` and `core/world_space.hpp`. The existing V8-hosted Script API methods `scene.spawn`, `scene.moveRuntime`, and `ecs.setPosition` now use this one conversion path instead of three separate f64-to-f32 casting routines. The existing public JavaScript surface and provider permissions are preserved; this is an operational Player binding, not a new V8 engine.
4. Other P0 contracts retained from the earlier phase: `WorldRebaseCoordinator`, `RuntimeTaskGraph` over the existing `TaskScheduler`, SceneWorld `RuntimeFrameEpoch`, `world_math_bridge` and Jolt/Core Math conversion adapters.

## Verified
- `cmake --build out/build --target northstarcpp_physics_jolt`: successful compile and link to `physics_jolt.dll`.
- `cmake --build out/build --target northstarcpp_physics_smoke`: successful build.
- `northstarcpp_physics_smoke.exe`: **PASS, exit 0** after resolving the Pawn wall regression and outdated fixture expectations.
- `cmake --build out/build --target northstarcpp_player --parallel 2`: **PASS**, including the rebuilt native Player JS domain handlers and runtime contracts.
- Selected CTest suite **8/8 PASS**: `northstarcpp_player_blueprint_physics`, `northstarcpp_world_foundation`, `northstarcpp_runtime_coordination`, `northstarcpp_scene_sectors`, `northstarcpp_scene_async_vfs`, `northstarcpp_gpu_asset_residency`, `northstarcpp_script_api_hierarchy`, `northstarcpp_jolt_physics`.
- V8/Player scripted bridge integration **2/2 PASS**: `northstarcpp_script_api_hierarchy_bridge` and `northstarcpp_player_bundled_scripting`.
- Extended Jolt/vehicle regression **12/12 PASS**: pickup orientation, native vehicle scene, vehicle ABI, triangle materials, streaming camera/physics, impact estimates, Jolt residency, native vehicle, vehicle cabin, provider selection and complete Jolt physics.
- Targeted `git diff --check` for modified tracked sources: **PASS**.
- No Git commit, push, production dist replacement, or Rockstar proprietary code copied.

## Known limitations: do NOT mark the complete roadmap done
- New static-solid motor sweep must be benchmarked at real open-world scale; it adds one narrowphase query per active walking fixed step, and requires steep-terrain, narrow-step, moving-platform and character-shape edge-case QA.
- **No integrated live World Origin rebase yet**. The previous transaction coordinator has no full set of registered ECS/Jolt/Animation/Camera/Nav/Render participants. A future fixed-step barrier must perform reversible translations and atomically publish the revision.
- SceneCellAsyncResidency still owns a separate Workers thread pool, despite the existing TaskScheduler. The CPU VFS/NEF8/GPU Residency components pass tests, but a single CPU/GPU/Physics readiness lifecycle is not in production.
- Runtime TaskGraph is compiled/tested but not yet driving the Player main loop. No second scheduler/pool should be added.
- V8 native spatial validation now covers three scene/ECS mutation entry points. It does **not** yet expose WorldOriginSnapshot as a callable engine API, and other domain APIs must be migrated to the same codec.
- The two intentional but inconsistent CharacterMotor defaults remain: `player_character_components.hpp` legacy QA/import migration creates a 5/8 m/s motor, while `player_blueprint_motor.hpp` defaults to 2.95/4.44 m/s. Normalize their ownership through explicit versioned content migration rather than silently rewriting existing character tuning.
- P1/P2 AI/navigation, world partition lifecycle, pose cache, save migration, GPU visual parity, replay/networking not implemented in this phase.
- No complete editor runtime startup acceptance, no clean-room rebuild, no GPU golden image or p95/p99 performance benchmark.

## Recommended next integration
1. Establish a single main-loop fixed-tick boundary; register and test Jolt + ECS + SceneWorld + Camera + Render rebase participants, including failure rollback and moving carrier tests.
2. Turn `RuntimeTaskGraph` into the scheduling facade for CPU-only prep work; replace the extra SceneCellAsyncResidency pool in a focused change with cancellation/epoch semantics, keeping its existing VFS and scene tests green.
3. Build an authoritative `ResourceHandle/ResourceState` coordinator over AssetStore, GPU residency, streamed Physics and SceneWorld, with per-frame budgets and fence-safe unload. Avoid a duplicate new asset store.
4. Extend V8/JS spatial codec and origin-epoch transport to all relevant service APIs; verify developer and runtime schemas agree.
5. Expand QA to full Player/Editor startup, GPU D3D12/Vulkan parity, large-world streaming and profiling before release.
