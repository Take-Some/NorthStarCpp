# NorthStarCpp — CharacterMotor migration and safe World Origin runtime boundary
Date: 2026-11-20
Workspace: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`

## Implemented

### CharacterMotor (data and authoring contract)
- `modules/api/include/northstarcpp/player_character_components.hpp` distinguishes `motor_version_legacy=1` from `motor_version_current=2`, preserving the fixed 24-byte little-endian float32 payload and the existing Pawn/Camera ABI v1.
- **v1** preserves the legacy imported Pawn baseline (walk 5, run 8, jump 5 m/s). Existing V1 scenes are read without rewrite.
- **v2** is issued for new Player Blueprint and new Qt Editor-created Pawn (walk 2.95, run 4.44, jump 5.35 m/s). Acceleration, air control, gravity scales remain 18, .35, 1.
- Existing scene-edit/import fallback paths retain v1; they must not silently retune authored actors.
- `player_blueprint_core.hpp` supports lookup and explicit writes for both Motor schema versions. `player_blueprint_factory.hpp` preserves the exact component version as it moves Motor from Pawn to a dedicated child entity.
- `player_blueprint_motor.hpp` reads both versions, rejects malformed child data, and provides explicit `migrate_motor_schema(scene,pawn)`. This v1->v2 upgrade **copies no float values and changes only the version**, after validation; repeat calls are idempotent. A user/editor explicitly invokes migration; runtime load does not.
- `tests/player_motor_migration_smoke.cpp` checks imported data, new Blueprint, exact payload preservation, independent child Motor, corrupted payload handling, idempotence and custom authored tuning.
- `tests/player_blueprint_smoke.cpp` updates the prior implicit 5/8 m/s test assumption: custom walk 6.25 requires custom run 8; strict motor validation is unchanged.

### World Origin transaction and native scripting
- `core/world_rebase.hpp` adds a production-safe required-participants contract: no origin publish if any named domain is absent.
- `SceneWorld::rebase_at_simulation_barrier` creates a strict coordinator that requires `ECS`, `Physics`, `Animation`, `Camera`, `WorldPartition`, `Navigation`, `Render`. Caller must hold an exclusive physics fixed-step barrier and retire render readers.
- `tests/runtime_coordination_smoke.cpp` adds a fail-closed test: partial participants neither change local actor coordinates nor increment World Origin revision.
- `window_script_bindings_host.cpp`: read-only native `engine.world.originSnapshot()` binding through the real Player ScriptRuntime/V8 host, with finite-value validation, full f64 JSON precision and string uint64 revision. No mutating/rebase methods are exported to scripts.
- `resources/sharedAssets/api/types/northstar-engine.d.ts`: `WorldRuntimeAPI` and `WorldOriginSnapshot` TypeScript contracts.
- `tests/player_world_origin_runtime_smoke.py`: isolated real-Player/V8 test using a temporary copy of `Projects/CharacterSwitchLab` with a test-owned script; verifies a native snapshot, exact decimal revision string and finite coordinates, then exits without altering the original project. Registered in CTest.

### Incidental compiler compatibility
- An independently modified `modules/host/physics_scene_residency.inc` used a local function name `near` conflicting with the Windows toolchain; renamed to `within_protection_radius` (no algorithm change) to unblock build. This file has additional modifications from other work; do not roll them back.

## Verified
- `cmake --build out/build --target northstarcpp_player_motor_migration_smoke northstarcpp_player_blueprint_smoke northstarcpp_player_blueprint_physics_smoke northstarcpp_editor_qt --parallel 2`: **PASS**, including `northstarcpp_player.exe` and `northstarcpp_editor_qt.exe`.
- `ctest --test-dir out/build --output-on-failure --parallel 2 -R '<targeted P0 regex>'`: **12/12 PASS**, including Motor Migration, Blueprint, Blueprint Physics, Character Components, Core Math/World, Runtime Coordination, Scene sectors, async VFS, GPU residency, Jolt Physics, Script API bridge and real Player World Origin runtime.
- `northstarcpp_player_world_origin_runtime` completes a real V8/Player run on a copied existing project: **PASS**.
- `git -c core.safecrlf=false diff --check` on scoped tracked files: **PASS** at verification before final report.

## Limitations / not production-accepted
1. The World Rebase entry point is deliberately **fail-closed**. ECS, Jolt, animation, camera, world partition, nav and renderer do not yet provide complete reversible position-shift adapters or a single real fixed-tick GPU barrier. **Full live rebasing is not implemented**, and cannot be enabled merely by installing the coordinator.
2. `SceneCellAsyncResidency` now uses `RuntimeTaskGraph` over the shared `asset_tasks()` scheduler for staged NEF8 packed reads and decode, resource-epoch validation and cancellation. This is a real NEF8 Streaming integration. Full Player simulation, GPU upload and Physics residency still lack a single authoritative resource lifecycle.
3. No full D3D12/Vulkan image parity, long-term moving carrier stress, hardware GPU timing, or multiplayer/net rollback acceptance.
4. `northstarcpp_player_bundled_scripting` test requires `Projects/NorthStarFirstPersonPlatform`, which is currently absent from the working tree; it fails *before Player startup*. A separate World Origin V8 integration test uses existing `CharacterSwitchLab` and passes. The original bundled fixture is not fabricated or silently replaced.
5. Tests and builds used the current working tree with unrelated concurrent modifications. No clean build, production deployment, commit or push. GTA proprietary source has not been imported or copied.

## Next required engineering sequence
- Add provider-neutral physics rebase extension to Jolt (and Bullet fallback), then ECS transform and SceneWorld spatial-index shift adapters; handle world-space authored data vs local simulation data carefully.
- Extend adapters to camera, animation root-motion, NavMesh, World Partition, scene cell bounds and renderer frame snapshots.
- Install a fully exclusive fixed-tick barrier across all live participants; only then call `SceneWorld::rebase_at_simulation_barrier` and publish revision; run moving vehicles and passenger preservation regression.
- Preserve and stress-test the existing NEF8 `read -> decode` TaskGraph on the shared executor. Extend the same ownership/epoch contract to Player simulation prep, GPU uploads/fence retirement and Physics residency, then validate CPU/GPU/Physics eviction.
- Validate .d.ts/native V8 contracts and full Editor/Player lifecycle in an independent clean build.
