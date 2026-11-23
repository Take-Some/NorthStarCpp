# NorthStarCpp — Core Math Migration P0/P1
Date: 2026-11-20
Scope: local working tree, implementation and scoped compilation/tests.
No commit, push, production distribution replacement or proprietary GTA V source copying.

## Outcome

The canonical original math declarations remain in `northstarcpp/core/math.hpp`.
This work **does not** introduce a second vector/quaternion/matrix implementation.

### P0: Physics adapter ownership
- New `modules/physics/jolt/jolt_math_bridge.hpp` owns Jolt-to-NorthStar spatial conversions, quaternion component conversion, finite checks and origin-relative rigid-body position conversion.
- `jolt.cpp` initial rigidbody position, `jolt_mesh.hpp` mesh vertices and `jolt_vehicle_methods.inc` wheel mount position now call Jolt adapter functions.
- A failed first link exposed a hidden dependency on `math::float3` constructors inside the plugin DLL. The fix moved checked relative-coordinate *component* conversion into header-only `core/world_space.hpp`, so the Jolt DLL can use the single core contract without statically linking a duplicate math implementation.
- Remaining direct Jolt constructions for solver-native data (forces, contact normals, axes, etc.) require individual audit. **Full Jolt conversion coverage is not complete.**

### P0: D3D12/Vulkan conventions
- Added `core/render_matrix_bridge.hpp`: `row_major_bytes`, explicit row-major indexing and CPU clip-space parity helpers.
- D3D12 `renderer_frame.cpp` now serializes canonical row-vector view-projection matrices through `row_major_bytes` for its CSM path.
- Vulkan CSM `renderer_csm.cpp` now uses canonical double-precision vector math. The GLSL depth shader consumes the same raw row-major bytes through its default column-major interpretation (transposed interpretation).
- CPU tests check multiplication equivalence with a translated point; both renderer DLLs compiled and linked.
- Full GPU pixel parity, all shader uniform layouts, clip-space Y inversion, and camera-cut tests are still pending. **Do not assume Vulkan/D3D12 visual parity from successful compilation.**

### P0: Duplicate math ownership
- Added `core/spatial_math.hpp` with double3, cross/dot/unit, float3 normalization, matrix translation and scalar interpolation.
- `animation/posture_ik.cpp` now uses the canonical finite/unit/translation helpers.
- `host/camera_cutscene.cpp` now uses the canonical interpolation function, preserving its existing angle-specific interpolation.
- Added `modules/vehicle/shared/kinematics.hpp`, owned by Vehicle, not by global Math: traffic planning and native vehicle dynamics use one stopping speed calculation.
- Native Vehicle smoke test passes. Remaining duplicate algorithms in Camera, Animation and Vehicle are not yet exhaustively audited.

### P1: Authoritative World Origin — scoped foundation
- `core/world_origin.hpp` supplies a thread-safe scene origin/revision snapshot, rejects stale generations and non-finite origins.
- `SceneWorld` owns a single origin handle and exposes a read-only snapshot/handle.
- `EcsWorld::world_position(entity, snapshot)` reports absolute coordinates from a live ECS entity.
- `PhysicsScene::world_body_position(index, snapshot)` reports absolute coordinates from a native body transform (when available).
- Both views take exactly the same immutable origin snapshot, without privately modifying world state.
- **Not production rebasing:** there is no fixed-step rebase coordinator, no ECS/Physics simultaneous position shift, no navmesh/streaming/render origin propagation and no origin epoch in NEF8. Only origin zero is wired as the scene default. Do not publish a nonzero origin in live gameplay until all participants share an atomic rebase protocol.

### P1: V8/JavaScript contract — scoped foundation
- Existing `@northstar/engine` declaration keeps exactly one `Vector3 { x:number;y:number;z:number }` script type.
- Added a type-only `WorldPosition = Readonly<Vector3>` and a type-only `WorldOriginSnapshot`. The revision is a decimal uint64 **string**, not a lossy JavaScript number.
- `tests/engine_api_spatial_contract_smoke.cjs` guards single-authority declarations and presence of native provider adapters.
- The new DTOs have **not** been exposed as a live V8 API. Still needed: runtime validation of finite coordinates, explicit f64->f32 cast behavior, frame revision checks and TypeScript/runtime parity.

## Build and test matrix

| Test or target | Result | Limit |
| --- | --- | --- |
| `northstarcpp_math_smoke` | PASS build, PASS run (exit 0) | Canonical ABI and CPU matrix parity, no GPU validation |
| `northstarcpp_physics_jolt` | PASS build/link | Native physics DLL, no full regression pass |
| `northstarcpp_animation` | PASS build | No character pose golden frame |
| `northstarcpp_render_d3d12` | PASS build/link | No D3D12 GPU capture |
| `northstarcpp_render_vulkan` | PASS build/link | No Vulkan GPU capture |
| `northstarcpp_runtime` | PASS static library build | No full Player/Editor startup |
| `northstarcpp_ecs_smoke` | PASS build and run (exit 0) | Read-only world position offset check |
| `northstarcpp_vehicle_native_smoke` | PASS (exit 0) | Native handling, not multiplayer/traffic-scale QA |
| `engine_api_spatial_contract_smoke.cjs` | PASS | Static gate, not live V8 |
| `northstarcpp_physics_smoke` | **FAIL** | Existing or new cause not established: Pawn wall stop x=1.178859; expected near 1.0 with 0.035 tolerance |

The full physics smoke failure must be triaged before merge/release. No tolerance changes were made to mask it; only diagnostics were added to show the observed x position.
Repeated `ninja: warning: premature end of file; recovering` and CMake GLOB changes were observed in the existing build tree. Prefer exclusive clean build sessions for final release QA. Several files elsewhere in the repository were already modified before this work; do not reset or overwrite them.

## Remaining acceptance gates

1. Resolve or establish prior baseline for Pawn-wall collision regression; rerun full Jolt+ECS smoke and multi-actor vehicle passenger stability tests.
2. Implement fixed-step World Origin rebase transaction: staged origin and epoch; paused/spatially safe ECS and physics updates; camera, animation, navigation, streaming and render frame origin propagation; atomic commit and recovery.
3. Add Jolt conversion coverage for all high-level API vectors, quaternions and transforms; retain native Jolt physics only inside provider.
4. Run actual D3D12/Vulkan GPU projection, CSM and skinning parity, matrix upload, clip depth and image captures at same origin and camera.
5. Connect runtime V8 spatial parsing/validation with a single provider-neutral schema, and ensure JS WorldOriginSnapshot revision is an exact uint64 string.
6. Add CI checks for ABI packing, FP edge cases (NaN/Inf, huge origin, ±0), double/f32 cross-origin precision, and shader transposition.
7. Build and launch complete Editor/Player on a clean configured toolchain; report p95/p99 CPU/GPU measurements and pass/fail as observed.

## Legal boundary
GTA V is used only as a high-level architectural reference. All actual functions and types added here are independent NorthStarCpp designs. No proprietary source implementation, shader, asset or metadata is copied.
