# NorthStarCpp P0 — SimulationClock, ECS Rebase and Unified Resource Lifecycle Foundation
Date: 2026-11-20
Workspace: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Scope: working implementation on existing native providers; no Rockstar code copied.

## Executive result
- **P0.1, actual physics tick:** implemented a new optional ABI for provider-owned completed 1/120 s substeps. Both Jolt and Bullet source providers export the clock. `PhysicsScene` queries the native provider extension without changing the stable physics core ABI, then `WindowSceneStreaming` publishes the actual fixed tick in `RuntimeFrameEpoch`; the render publication gate verifies that tick. Real Jolt build+regression passed. Bullet provider source modified but not included in the currently configured CMake target set, so no Bullet build/QA claim.
- **PIE Step corrected:** the existing `PieFrameStepper` step command was 1/60 s (two native physics substeps); it now submits 1/120 s (one). Pause/Resume cancellation behavior retained.
- **P0.2, real ECS participant:** implemented a reversible provider-neutral `EcsWorld`/Flecs `RebaseParticipant` which validates the complete captured ECS snapshot at prepare time, translates the underlying ECS entity transforms at apply, and restores all snapshots on rollback. Tested against a real Flecs-backed scene plus injected downstream Physics failure and stale transform. **Jolt body rebase, nav, animation, camera, partition and render rebase are NOT implemented or activated.** The production coordinator remains fail-closed with its full required provider list.
- **P0.3, resource identity & readiness:** implemented `ResourceLifecycleRegistry` with `ResourceHandle(kind,id,generation)`, independently settable CPU/Physics/GPU readiness, owners, retiring status and real completed GPU fence required before collection. Recycled IDs reject stale callbacks. Integrated **scene-cell resources** into `WindowSceneStreaming` via per-cell handles. CPU readiness reflects NEF8 payload status and Physics readiness reflects successfully completed scene residency synchronization; GPU remains **unset** pending the renderer/GpuAssetResidencyManager bridge. The registry is not a replacement AssetStore/GPU manager, and it is not yet complete cross-asset lifecycle management.

## Modified files
### P0.1
- New `engine/northstarcpp/modules/api/include/northstarcpp/physics_clock_plugin.h`: `NorthStarPhysicsClockApi` exposes completed ticks and fixed dt with ABI/size checking.
- `engine/northstarcpp/modules/physics/jolt/jolt.cpp`: increments provider counter per successful 120 Hz Jolt integration, exports optional provider extension.
- `engine/northstarcpp/modules/physics/bullet/bullet.cpp`: equivalent counter and optional extension (not compiled in current configuration).
- `engine/northstarcpp/modules/host/module_contracts.hpp`: ABI validation for clock extension.
- `engine/northstarcpp/modules/host/physics.cpp`; `modules/api/include/northstarcpp/physics.hpp`: `PhysicsScene::completed_fixed_ticks()` and `fixed_step_seconds()` interface.
- `engine/northstarcpp/modules/editor/window_scene_streaming.hpp/.cpp`: frame epoch now takes actual PhysicsScene fixed ticks rather than hardcoded 0 when physics exists.
- `engine/northstarcpp/modules/editor/window_runtime_frame_loop.inc`: checks current provider clock before render, and bypasses SceneWorld gate for CityRoot-specific render paths that explicitly do not consume SceneWorld.
- `engine/northstarcpp/modules/editor/qt_pie_command_state.hpp`; `tests/qt_pie_command_state_smoke.cpp`; `tests/runtime_frame_scheduler_smoke.cpp`: one physical substep per manual Step with original Pause/Resume semantics.
- `tests/physics_smoke.cpp`: validates physics tick starts at zero, zero-delta pause does not advance, 1/120 takes one tick, 1/60 takes two ticks. Original physics test tolerances unchanged.

### P0.2
- New `engine/northstarcpp/modules/api/include/northstarcpp/core/ecs_rebase_participant.hpp`: captures real `EcsWorld` entity state, rejects mutation between capture and exclusive barrier, bounds-checks local positions, changes actual ECS transforms, restores on rollback.
- New `tests/ecs_rebase_smoke.cpp`: actual provider-backed Flecs entity translation, origin revision, injected downstream failure rollback and stale scene protection.
- `engine/northstarcpp/CMakeLists.txt`: registered `northstarcpp_ecs_rebase` smoke linking runtime and real Flecs provider.

### P0.3
- New `engine/northstarcpp/modules/api/include/northstarcpp/core/resource_lifecycle.hpp`: typed resource identity/generation, independent readiness bits, owner refcount, retiring and GPU fence collection.
- `tests/runtime_coordination_smoke.cpp`: test independent CPU/Physics/GPU readiness, stale handle rejection after generation reuse, deferred GPU fence collection, refcount and duplicate ID policy.
- `engine/northstarcpp/modules/editor/window_scene_streaming.hpp/.cpp`: registers scene cell handles against SceneWorld source cells, refreshes when NEF8 streaming transitions or payload changes, invalidates on VFS remount/rebuild and on changing Physics residency service. GPU state deliberately not spoofed.

## Verified against current working tree
- `cmake --build out/build --target northstarcpp_physics_jolt northstarcpp_player northstarcpp_runtime_coordination_smoke`: PASS.
- `cmake --build out/build --target northstarcpp_physics_smoke northstarcpp_runtime_coordination_smoke`: PASS; direct smoke executables EXIT 0.
- `cmake --build out/build --target northstarcpp_ecs_rebase_smoke`: PASS; ECS native rebase smoke EXIT 0.
- `cmake --build out/build --target northstarcpp_pie_command_state_smoke northstarcpp_runtime_frame_scheduler_smoke`: PASS.
- `cmake --build out/build --target northstarcpp_player ...`: PASS with per-cell ResourceLifecycle integration.
- `cmake --build out/build --target northstarcpp_editor_qt --parallel 4`: PASS.
- Targeted CTest **12/12 PASS** (World Foundation, Runtime Coordination, ECS Rebase, PIE Command State, Runtime Frame Scheduler, Jolt Physics, Flecs ECS, Scene Runtime Jolt, Scene Async VFS, Scene Sectors, GPU Asset Residency and real V8/Player World Origin Runtime). No broad CTest sweep or same-scene D3D12/Vulkan visuals.
- A concurrent edit to `world_foundation.hpp/.cpp` initially caused a build mismatch in TerrainStreamer constructors; a later workspace refresh repaired it and subsequent ECS/Player/Editor build PASS. The incompatible files were not overwritten by this task.

## Outstanding production blockers
1. **Global physics tick owns time but is not all-system deterministic:** Script/Animation/AI continue to use render frame seconds; one unified fixed-tick simulation barrier and replay-grade ordering remain to be implemented. `RuntimeFrameEpoch` now carries real physics tick for simulation/scene publication. NEF8 data decoding may continue using `fixed_tick=0` under `EpochRequirement::assets` because only VFS generation matters for those bytes; this is intentional.
2. **ECS participant only:** Jolt/Bullet need reversible state shifts of all bodies, terrain meshes, moving kinematic targets, vehicle frames, and cached contacts; a scene/ECS-only shift would desynchronize the world and is not auto-enabled. Add native physics rebase ABI with strong rollback, then Camera, Animation, Navigation, Partition, Render, all at one fixed-tick barrier.
3. **Incomplete GPU/Physics resource handshake:** `ResourceLifecycleRegistry` is now used for scene-cell CPU/Physics readiness but real per-mesh/per-texture GPU upload tickets, actual fence values and Physics geometry ownership have not been mapped into the shared resource handle. GPU readiness is never manufactured from CPU presence. No GPU resource evictions are performed by this new registry.
4. **TaskGraph coverage:** NEF8 staged read->decode runs in the existing `RuntimeTaskGraph` on shared `asset_tasks()`. Full simulation/animation/render preparation is not scheduled through a unified DAG.
5. **End-to-end stress/QA:** no proven large city 15-minute traversal, passenger rebase drift benchmark, real dual-provider image parity, or production install. Bullet source extension is not built in this configuration.

## Next integration gates
- Physics world rebase module: Jolt/Bullet `prepare/apply/rollback` with complete body/terrain/vehicle updates, consistent snapshots and fixed-tick global barrier. Verify multi-entity origin invariance and downstream failure rollback.
- GPU Resource Lifecycle Adapter: bind `GpuAssetResidencyManager` upload ticket and actual transfer/render fences to per-asset generations; integrate physics geometry and SceneWorld activation gates.
- Frame scheduler: transform Script/Physics/ECS/Animation event boundaries to a coherent fixed-step owner and immutable render snapshot while retaining provider isolation.
- Profile full scene, moving CityRoot and payload churn under memory budgets; compare D3D12/Vulkan on identical assets/camera.

Git commit/push, production dist replacement and upstream GTA source transplant were not performed. Current worktree contains unrelated pre-existing edits and pending deletions; do not discard them.
