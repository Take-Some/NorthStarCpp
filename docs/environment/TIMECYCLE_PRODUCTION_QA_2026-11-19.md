# NorthStarCpp — TimeCycle production QA (2026-11-19)

**Release gate: BLOCKED.** All changes remain in the source working tree; no production dist, release bump, commit or push.

## Verified

- `main.nscn` NEF8 Highway 101 prologue: 107 scene objects, X 836..854, Y 27.55..33.88, Z 2155..2305.
- `Projects/KaylaNightCity/main.nscn.sky.json` binds `assets/timecycles/highway101_prologue.xml` (4 clock keys; 2 weather zones).
- `northstarcpp_sky_project_vfs_contract_smoke`: PASS, real asset VFS mounting + profile lookup (C++17 due bundled Boost).
- `northstarcpp_sky_environment_volumes_smoke`: PASS, weather/interior/underwater, borders, priorities, XML, clock invariants.
- `northstarcpp_sky_ambient_queries_smoke`: PASS, bounded async atmosphere samples with snapshot isolation. **Not GI**.
- `northstarcpp_player`: build PASS after environment feedback and underwater Filmic PostFX integration.
- Qt Editor timeline scrub is connected to GPU viewport, no gameplay clock side effects; no automated mouse-driven GUI QA yet.
- GPU framebuffer smoke: Vulkan and D3D12 PASS, 23 captures each. One sky-atlas upload during uniform/volume transitions.

## 1,000-frame Night City measurements (ms)

| Metric | Vulkan p95 / p99 | D3D12 p95 / p99 |
|---|---|---|
| Frame interval | 46.252 / 52.292 | 66.557 / 89.086 |
| CPU wall | 46.218 / 51.669 | 66.534 / 87.232 |
| GPU timestamp | 15.670 / 16.366 | 23.467 / 26.489 |
| CPU rendering | 43.726 / 48.683 | 41.401 / 61.145 |

Reports: `out/qa/timecycle_nightcity/{vulkan,d3d12}.json`. These are **whole game frames**, not TimeCycle-only cost; GPU readback/timing may affect synchronization. No approved release performance budget exists.

## Visual parity mismatch

The 23 matched frame pairs in `gpu_visual_parity.json` show considerably darker D3D12 sky: mean luminance Vulkan/D3D12 noon **128.58/72.21**, sunset **68.57/37.02**, inside weather volume **108.15/63.43** (uncalibrated 8-bit values). Thus build success and GPU readback PASS do **not** constitute visual parity.

## Open issues

1. Match exposure, transfer functions, tone mapping, and evaluate color-managed frames.
2. Reproduce and diagnose an intermittent Vulkan `0xC0000005` previously seen; a later 1,000-frame run passed.
3. Run GUI click-through of GPU TimeCycle scrubbing, Cancel/Save and scene reload.
4. Traverse actual authored highway zones during gameplay; imported Night City districts lack authoritative scene-space boundaries.
5. Add actual weather particle systems, rain audio assets, underwater reverb/filters and water distortion; current `environment.feedback` events and Filmic grade form only the integration foundation.
6. Repeat benchmarks with warmup and controlled GPU/CPU timing budget.

`python tools/qa/timecycle_production_gate.py` writes `out/qa/timecycle_nightcity/production_gate.json` and returns exit code **3** until all required production evidence is available. Do not relax checks merely to pass the gate.
