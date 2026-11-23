# Cyberpunk D3D12 hot-path — 2026-11-21

Scene: Projects/CyberpunkRendererBenchmark/official_benchmark.nscn, 17,989 objects in measured runs; 660,118 bytes; SHA256 prefix e18efe355d8eb47b7dd08177. Local changes only; running Player not terminated.

## Changes
- Viewport: avoid redundant Jolt orientation lookup for static V3 objects and trig for authored identity rotation.
- Existing resident indexed GPU meshes: opaque blend_mode 0 PBR may use original albedo RGB despite non-255 texture alpha. Masked, translucent, skinned and custom-shader materials retain fallback. Legacy QA switch: NORTHSTARCPP_RIGID_REQUIRE_OPAQUE_TEXELS=1.
- D3D12: dedicated command allocator/list with bounded 64-MiB batched immutable VB/IB copies; same GPU direct queue orders uploads before rendering; one fence per batch. Upload staging retained until fence completion, reclaimed even if frames become identical. Legacy: NORTHSTARCPP_DISABLE_BATCHED_RIGID_UPLOAD=1.
- D3D12: skip recreating unchanged rigid material SRVs and constants. Invalidate when heap grows or matrices/materials/textures change. Legacy: NORTHSTARCPP_DISABLE_RIGID_SRV_REUSE=1.
- D3D12: reuse identical rigid frame list without re-uploading constant data. Legacy: NORTHSTARCPP_DISABLE_RIGID_FRAME_REUSE=1.
- Early native frustum prepass is opt-in only because cold benchmark results were inconsistent: NORTHSTARCPP_ENABLE_EARLY_MESH_CULL=1; existing later conservative bounds test remains.
- Extended WARP smoke tests two meshes uploaded together, identical repeated frames, changed transforms, invalid range, and GPU-fence-safe retirement.

## Verification
D3D12 DLL compiled; Viewport static library compiled. WARP optimized and fallback tests PASS. Separate isolated QA Player D3D12 El Coyote smoke PASS after latest upload staging retirement change. Isolated executables: out/qa/cyberpunk_perf_bin/. JSON profiles: out/qa/cyberpunk_streaming/.

## Measurements — 17,989-object scene, 75 cold frames
| Metric | SRV reuse disabled | Enabled |
| --- | ---: | ---: |
| CPU renderer p50 | 196.29 ms | 181.05 ms |
| CPU frame p50 | 251.20 ms | 227.90 ms |
| GPU p50 | 41.36 ms | 38.35 ms |
| Average FPS, including startup | 2.76 | 2.80 |

Separate 60-frame batch-vs-per-mesh upload: CPU frame p50 261.53 ms vs 227.26 ms; GPU p50 42.33 vs 33.20 ms, but CPU p95 worsened in one run. These short cold profiles do not prove steady-state improvements.

## Remaining
Still severely CPU renderer bound: many native materials create world-space triangle streams. GPU indirect draws for rigid batches, GPU Hi-Z visibility/occlusion for indexed instances, material graph and alpha parity, multi-frame async residency, repeated warmed benchmarks and visual pixel comparisons are NOT finished. No high-FPS/production acceptance, no production dist replacement, no commit/push.
