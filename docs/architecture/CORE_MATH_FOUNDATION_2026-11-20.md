# NorthStarCpp: Single Canonical Core Math Foundation

Date: 2026-11-20. Scope: independent NorthStarCpp implementation and migration contract.

## Authority and source ownership

The only source of native vector, matrix, quaternion and geometry declarations is:

- `engine/northstarcpp/modules/api/include/northstarcpp/core/math.hpp` — canonical definitions, relocated from the existing `math.hpp` without changing class layouts or signatures.
- `core/types.hpp` — fixed-width integer and floating-point vocabulary, bytes and domain-safe identity handles.
- `core/math_conventions.hpp` — documented coordinate and numeric conventions.
- `core/world_space.hpp` — optional double-precision world position / local-float conversion boundary (not another vector/matrix implementation).

Compatibility layers, **not independent implementations**:

- `northstarcpp/math.hpp` now includes `core/math.hpp` only.
- `northstarcpp/math_float3.h`, `math_quaternion.h`, etc. remain legacy include shims until their consumers migrate.
- `northstarcpp/type_extensions.h` projects legacy global s8/u8/.../f32/f64 names to the canonical `core::` fixed-width scalars. The historical pointer/string aliases remain compatibility declarations.
- `modules/core/math_*.cpp` retain exactly one implementation each of the existing native methods. Moving headers does **not** create parallel compiled math backends.

This is a **canonicalization of the existing math**, not a sudden replacement of its algebra, floating-point behavior or binary serialization.

## Numeric and spatial contract

| Area | Canonical contract | Migration notes |
| --- | --- | --- |
| Integers | `core::i8/u8/i16/u16/i32/u32/i64/u64` via `<cstdint>` | No platform-dependent `long` in public wire formats |
| Scalars | `core::f32` and `core::f64` | IEEE 754 implementation of native `float/double`; compile-time width guards |
| Bytes | `core::Byte = std::byte` | Wire endianness and alignment must be defined explicitly by each codec |
| Identities | `core::Id64<Domain>`, `EntityId`, `AssetId`, `SceneId`, `PhysicsQueryId` | Identical 64-bit layout, no silent cross-domain conversions; not yet the public runtime ID ABI |
| Local math | `math::float3`, `float4`, `float4x4`, `quaternion`, `aabb`, etc. from `core/math.hpp` | Existing methods and layout preserved |
| World position | `math::WorldPosition` (`f64` fields) | Relative origin conversion to `math::float3`; no automatic rebasing in runtime yet |
| Matrices | 4 rows, row-vector multiplication; translation in the fourth row | Backend adapters own clip convention adjustment |
| Axes | X right, Y up, tested forward +Z; one world unit treated as one meter for new code | Audit asset importer, camera, physics and authored scenes before enforcing globally |
| Angles | Internal trig and FOV in radians, existing scene Euler authoring in degrees | Explicit conversion at import and script boundaries |
| Numeric representation | Standard binary numeric types, not a private base-2/base-10 number format | Use well-defined parsing/formatting for base 2/10/16; do not reinvent integer/floating-point hardware representation |

The choice of a rendering clip convention, handedness label, depth-buffer policy, packing and row/column-major shader layout is **not** made implicitly by renaming types. Verify on both D3D12 and Vulkan before imposing a single adapter policy.

## Dependency rule

```text
NorthStar native core: core/types.hpp → core/math.hpp → core/world_space.hpp
                                ↓
          Scene / Physics / Animation / Render / Editor / Assets
                                ↓
       Native provider adapters and V8/engine SDK public contracts
                                ↓
                       Game scripts and mods
```

A subsystem must not define a competing math::Vec3, quaternion or matrix, create a new numeric constant policy, or bypass its provider to call Jolt/Vulkan/D3D12 from gameplay. The physics provider may depend on the core math types and convert to/from Jolt **only in the adapter**. Render backends convert to native GPU layouts **only in their adapters**. C++ engine internals may call their owning native module as appropriate; the public gameplay/editor/mod API must not bypass the service contract.

## Migration stages

1. **Completed foundation:** move declarations into `core/math.hpp`; legacy forwarding header; canonical scalar aliases; spatial conventions and strong identity types; mathematical smoke test.
2. **Native adopter pass:** convert relevant public module includes to `core/math.hpp` and `core/world_space.hpp` without changing runtime scene file layout. Audit repeated independent math helpers across camera/animation/render/physics; consolidate only proven duplicates.
3. **World precision:** make world-space origin service authoritative, implement scene and physics rebasing transactions, propagate origin revision through spatial index, actor transforms, IK and camera snapshots; GPU sees local floats. Preserve existing v2/v3/NEF8 compatibility via versioned conversion.
4. **Cross-provider boundary:** explicitly test Jolt, D3D12, Vulkan, JS/V8 conversion, quaternion handedness, transforms and resource IDs. Add assertion/CI enforcement of include ownership and domain boundaries.
5. **Runtime validation:** build full editor/player, test same scenes on both GPUs, run moving-passenger and animation IK regressions, report precision and frame-time p95/p99. Do not call this stage complete merely because the core unit test passes.

## Validation record

- Target `northstarcpp_math_smoke` built with installed CMake + MinGW/GCC after the changes.
- Executable `out/build/northstarcpp_math_smoke.exe` exited with status 0.
- Existing `math_smoke.cpp` augmented with layout guards, ID-domain checks, radians, large double-origin conversion, roundtrip and invalid-input checks.
- Existing Ninja build printed `warning: premature end of file; recovering`; compilation and test nonetheless completed successfully. Investigate the Ninja log separately if it recurs under clean regeneration.
- No full game/editor build or performance/golden-frame acceptance performed as part of this change.

Reference comparison with the inspected local GTA V tree is conceptual only. No Rockstar proprietary code, structures, binary assets or shaders are introduced by this work.
