# NorthStarCpp — Cyberpunk scene streaming and renderer load profiling

Date: 2026-11-21. Local QA, no commit/push, no source-game assets modified.

## Existing test maps
- `Projects/CyberpunkRendererBenchmark/benchmark_elcoyote.nscn`:
  imported El Coyote Cojo benchmark neighborhood; 1,257 Flecs entities.
- `Projects/CyberpunkRendererBenchmark/official_benchmark.nscn`:
  larger installed benchmark scene; 5,437 Flecs entities.
- These are existing project scenes, not procedurally substituted demo geometry.
  Imports are incomplete relative to the original game's full rendering.

## Defect and CPU-side changes
- Previously, `WindowSceneStreaming::prefetch_assets()` inspected a fixed
  list of the first 32 unique asset references. Once those were already queued,
  completed or failed, later unique references still never entered the list.
  Dense scenes could starve later assets indefinitely.
- `WindowSceneStreaming` now generation-stamps all demanded asset references
  (stable SceneWorld string_views), prioritizes visible over merely resident
  content, and only fills its 32-slot window with unknown/not-yet-requested paths.
  This is allocation-stable per frame, reset on scene change, and retains
  frame-budget admission, a 64-active-request cap and error handling.
- Completed CPU prefetch requests release their handles immediately; a small
  success marker remains while the asset stays demanded. CPU prefetch does not
  assert GPU readiness. The AssetStreaming CPU LRU may evict unpinned data.
- The native YDD/YDR + YMAT/YTD viewport decoder now has **two** bounded worker
  threads rather than one. No decode occurs synchronously on the rendering
  thread. The underlying VFS provider still serializes some I/O.
- Added opt-in short profiling mode `NORTHSTARCPP_PROFILE_ALLOW_SHORT=1`
  allowing >=60 frames. Production profiling still requires >=1,000.
- Reproducible QA driver:
  `tools/qa/profile_cyberpunk_streaming.py`.

## Real QA validation
- Release `northstarcpp_player` relinked: PASS.
- `northstarcpp_frame_qos_visibility_smoke`: PASS, includes 512 distinct
  scene asset references, no permanent starvation, duplicate suppression,
  and scene-switch reset checks.
- `northstarcpp_viewport_native_preload_smoke`: PASS, including concurrent
  two-worker decode, failure propagation, nonblocking enqueue, shutdown.
- Real runtime-init smoke:
  - El Coyote: PASS, startup ~476 ms, 1,257 Flecs entities.
  - Official: PASS, startup ~688 ms, 5,437 Flecs entities.
- Real Vulkan short smoke:
  - El Coyote: PASS, wall ~1.29 s.
  - Official: PASS, wall ~3.70 s.
- 1,000-frame El Coyote attempt timed out after 75 s and produced no complete
  profile; it must not be counted as a pass.
- Short GPU profiles used Vulkan, Jolt, no other scene edits, and collected
  real GPU timestamps (119/120 and 59/60 samples respectively).

| Measured metric | El Coyote, 120 frames | Official, 60 frames |
| --- | ---: | ---: |
| Mean FPS | 10.9736 | 2.5516 |
| 1% low FPS | 1.4919 | 0.8177 |
| CPU frame wall p50 | 80.3673 ms | 201.6411 ms |
| CPU frame wall p95 | 96.0152 ms | 1129.3334 ms |
| GPU frame p50 | 47.7630 ms | 87.5942 ms |
| GPU frame p95 | 48.2464 ms | 124.8455 ms |
| Scene streaming CPU p50 | 0.4978 ms | 2.8758 ms |
| Scene streaming CPU p95 | 0.5770 ms | 3.1311 ms |

Before introducing the second model-decode worker, a separate 120-frame
El Coyote profile on the already-updated prefetch path showed 10.6204 mean FPS,
82.2468 ms CPU p50 and 47.7653 ms GPU p50. This is a **single unpaired
diagnostic run**, not controlled A/B evidence of a measured speedup.

## Remaining performance bottleneck
- The dominant CPU and GPU cost is rendering and material batching, NOT
  `WindowSceneStreaming::update()`: the latter was <3 ms p50 in both maps.
- Vulkan's material vertex buffer expanded successively to 256 MiB during
  El Coyote loading. Its `ensure_material_vertex_capacity` path waits for
  GPU idle on growth. The viewport repeatedly generates world-space material
  triangles while the provider repeatedly CPU-projects/transfers them.
- These facts explain the need for immutable resident GPU vertex/index
  buffers, per-instance transform uploads, GPU indirect draws and GPU
  visibility/Hi-Z. None of those major changes is claimed implemented here.
- Full-scene FPS remains inadequate and first-frame visual completeness,
  p95/p99 memory residency, and controlled cold/warm multi-run A/B testing
  are not yet accepted. The short QA metrics are primarily diagnostic.

## QA command
```powershell
python tools/qa/profile_cyberpunk_streaming.py --scene benchmark_elcoyote --frames 120
python tools/qa/profile_cyberpunk_streaming.py --scene official_benchmark --frames 120
```

Logs and JSON frame reports:
`out/qa/cyberpunk_streaming/`.
