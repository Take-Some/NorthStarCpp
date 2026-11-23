# NorthStarCpp — Hardware per-material draw timestamps

Date: 2026-11-22. Native engine.render implementation, GCC/MinGW.
Status: P1: opaque authored PBR material draw scopes verified on D3D12 and Vulkan.
Not full per-material cost for every shader, every render pass or KaylaNightCity.

## Implemented

### Optional provider ABI

- `engine/northstarcpp/modules/api/include/northstarcpp/render_material_timing_api.h`
- ABI v1 `NORTHSTARCPP_RENDER_MATERIAL_TIMING_MODULE_ABI = 0x524d5403`
- Report contains up to 32 GPU-timestamp scopes per submitted frame:
  `material_id_hash`, `pso_variant_hash`, `batch_index`,
  `vertex_count`, `pass_kind`, `valid`, `gpu_ms`.
- `timestamp_frequency_hz`, `scope_count` and `truncated` are
  provided to reject stale, invalid or incomplete captures.
- Material ID = stable FNV-1a of the existing VFS material reference
  (zero if not provided); PSO variant ID = hash of compiled graph
  prefix + blend mode + pass kind. These are **stable diagnostic keys**,
  not native pipeline pointers.
- Validates new extension table in `modules/host/module_contracts.hpp`.
  Host and Qt use the shared `Viewport::gpu_material_timing()` API.
- Opt-in at renderer creation: `NORTHSTARCPP_MATERIAL_TIMING=1`.
  Otherwise no extra pool, query writes or GPU readback.

### Actual D3D12/Vulkan capture

- Dedicated 64-timestamp GPU query pool (2 queries per measured batch)
  separate from existing five frame-pass timestamps.
- Timestamp start/end directly bracket opaque authored material draw:
  D3D12 `DrawInstanced` / `ExecuteIndirect`; Vulkan
  `vkCmdDraw` / `vkCmdDrawIndirect` during the GBuffer pass.
- The backend records the metadata at command submission, then reads
  resolved device query data only on an explicit diagnostic request.
  No GPU wait is added after each draw.
- Supports up to 32 measured draws per frame, with truncated count.
  These scopes do NOT include skinned, rigid, multilayer, translucent,
  shadow or UI draws in this increment.
- Vulkan retains the original source material index when sorting
  transparent draw batches so VFS material identity stays correct.
- Qt Material Preview has **Sample Material Draw GPU**, clearly
  separate from **Sample GPU Timestamps** (whole frame) and
  **Benchmark GPU (64 frames)** (whole preview scene).

### Reproducible 64-sample diagnostic benchmark

Opt-in test:
`NORTHSTARCPP_MATERIAL_TIMING_BENCH=1` plus
`NORTHSTARCPP_MATERIAL_TIMING=1`.

- Same scene, same isolated YMAT, same preview sphere, same camera,
  studio light and 540 submitted vertices.
- Eight warm-up frames, followed by 64 complete device-timestamp
  readbacks; rejects changing batch, VFS Material ID, PSO hash,
  vertex count and invalid samples.
- Emits p50/p95/p99 and 64 sorted GPU ms samples into JSON when
  `NORTHSTAR_MATERIAL_DRAW_BENCH_DIR` is set.
- **One benchmark run per backend is not a controlled same-device
  comparison of pre-SSA vs post-SSA shader PSOs**. D3D12/Vulkan GPU
  schedulers, timestamp fences and shader translation differ.
- The timestamp bracket includes query and scheduling overhead; it
  does not measure shader ALU alone. At these small durations this
  overhead can be significant.

## Hardware verification

| Metric | D3D12 | Vulkan |
|---|---:|---:|
| Opt-in per-material smoke | PASS | PASS |
| Warm-up frames | 8 | 8 |
| Valid draw timestamp samples | 64 | 64 |
| Exact batch index | 0 | 0 |
| Input vertices | 540 | 540 |
| Material ID hash | cdd57bdfe690b457 | cdd57bdfe690b457 |
| PSO variant hash | afb3ac0debeaeff9 | 4c483edf5a6e8d59 |
| GPU draw p50 | 0.065536 ms | 0.030720 ms |
| GPU draw p95 | 0.065728 ms | 0.0313824 ms |
| GPU draw p99 | 0.06616384 ms | 0.0320176 ms |

The separate single-frame samples seen before the benchmark were
0.065504 ms on D3D12 and 0.025856 ms on Vulkan. Do not interpret either
single samples or the two cross-provider p50 values as a throughput ranking.

`out/qa/material_draw_profile_ab/material_draw_d3d12.json`
`out/qa/material_draw_profile_ab/material_draw_vulkan.json`

## Image regression

With material profiling disabled and enabled, the same QA scene was
rendered and captured at fixed output resolution. D3D12 screenshots
match exactly (identical PNG SHA-256); Vulkan screenshots also match
exactly. Hardware instrumentation has not changed the output pixels
in this smoke fixture.

Source snapshots are kept in:
- `out/qa/material_draw_pixel_0` (profiling disabled)
- `out/qa/material_draw_pixel_1` (profiling enabled)

## Build and test acceptance

- D3D12 and Vulkan native provider DLLs compiled/linked successfully
  through the GCC/CMake build.
- Viewport/Qt Editor C++ objects and the smoke test compiled, and both
  the Qt Editor executable and GPU smoke test linked successfully
  through the *exact generated compiler/linker commands*.
- Five existing focused Material Graph/Qt CTest cases passed without
  enabling the new profiling mode.
- Two opt-in hardware scopes and two 64-frame per-batch benchmarks
  passed with valid device timestamp reports.
- All relevant changed source files passed `git diff --check`.

**Production-build blocker unrelated to the profiling change:**
the full editor CMake target currently attempts to republish the shared
NSP and fails with:

`Asset pipeline ERROR: YMAT member identity changed:
characters/garments/formal_vest/materials/appearance.ymat;
migrate explicitly`

The shared YMAT, shared NSP and registry have NOT been migrated or
overwritten to bypass this failure. The manually linked editor/test are
QA builds, not clean production release acceptance.

## Rerun (PowerShell from NorthStarCpp)

```powershell
$env:NORTHSTARCPP_MATERIAL_TIMING = '1'
$env:NORTHSTARCPP_MATERIAL_TIMING_BENCH = '1'
$env:NORTHSTAR_MATERIAL_DRAW_BENCH_DIR =
  "$PWD\out\qa\material_draw_profile_ab"

$env:NORTHSTARCPP_RENDER_PROVIDER = 'd3d12'
ctest --test-dir out/build -V -R '^northstarcpp_qt_material_function_gpu$'

$env:NORTHSTARCPP_RENDER_PROVIDER = 'vulkan'
ctest --test-dir out/build -V -R '^northstarcpp_qt_material_function_gpu$'
```

For interactive Qt profiling, set `NORTHSTARCPP_MATERIAL_TIMING=1`
before launching `out/build/northstarcpp_editor_qt.exe` and use
`Sample Material Draw GPU` in Material Preview.

## Next genuine performance milestone

1. Add opaque/skinned/rigid/multilayer/forward material paths to the
   scoped query capture, with correct VFS/material/PSO identities and
   query recycling across frames.
2. Implement a **same-renderer A/B shader variant** fixture toggling
   pre-optimization and post-optimization graphs while holding
   geometry, camera, lights, textures, PSO features and GPU state
   constant; alternate order and repeat runs to minimize thermal drift.
3. Produce cold/warm shader and PSO compilation CPU time, driver
   instruction/sampler/temporary register statistics, and shader
   disassembly/validation per backend where available.
4. Implement multi-frame controlled KaylaNightCity captures and compare
   frame time, GPU material scope distributions and 1% lows, not only
   standalone Material Preview results.
5. Repair the pre-existing shared YMAT identity migration separately
   and complete clean production packaging.

All work is local. No commit/push or distribution overwrite.
