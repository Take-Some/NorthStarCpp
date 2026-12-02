# Startup Cinematic V4 — 2026-11-24

## Changes
- Optional `volumetric_background` manifest switch, enabled for the official intro. Continuous global timeline across logo and credits; one volume density field and camera trajectory, reactive spectral illumination, final shader blackout. Legacy project manifests retain the original behavior.
- Compositor variants 10 (credits) and 11 (isolated reactive logo); no Render ABI expansion. Volumetric sampling uses absolute sequence time, not resetting at clip boundaries.
- QA GPU capture explicitly overlays working-tree HLSL/SPIR-V in a temporary project to avoid stale runtime archives.
- Extended existing GPU smoke executable with `profile WIDTH HEIGHT` and `av WIDTH HEIGHT` modes. Verified actual render resolution through GPU readback. A/V uses the original NAC source muted during QA so other sessions are not interrupted. Queries device cursor before and after draw; this measures audio advance during draw, NOT physical display-to-speaker latency.

## Measured GPU frame timing
12 samples per configuration after two warmup draws. CPU draw includes submission/presentation waits; GPU readback/timing queries are not in the production hot path. Values are milliseconds. Concurrent Player session was not terminated; repeat under isolated conditions for final acceptance.

| Provider | Resolution | GPU mean | GPU p95 | CPU draw mean |
| --- | --- | ---: | ---: | ---: |
| Vulkan | 1920x1080 | 5.263 | 5.710 | 19.062 |
| Vulkan | 2560x1440 | 8.788 | 9.782 | 19.232 |
| Vulkan | 3840x2160 | 17.848 | 20.790 | 32.384 |
| D3D12 | 1920x1080 | 22.062 | 35.105 | 22.826 |
| D3D12 | 2560x1440 | 27.236 | 39.205 | 23.136 |
| D3D12 | 3840x2160 | 24.628 | 32.938 | 49.083 |

## Device cursor versus draw (1080p)
| Provider | Samples | Mean advance | p95 | max |
| --- | ---: | ---: | ---: | ---: |
| Vulkan | 90 | 15.689 | 17 | 19 |
| D3D12 | 90 | 10.144 | 22 | 55 |

This does not establish physical A/V skew or sample-accurate presentation. External photodiode/audio loopback or a calibrated synchronized recording and present timing are needed.

## Validation
- HLSL runtime compilation / Vulkan SPIR-V compilation and GPU captures.
- 7/7 startup manifest, D3D12/Vulkan GPU, audio timeline, Qt and both Qt GPU preview tests passed (28.38 s).
- Player window translation unit compiled; isolated Qt smoke linked.
- Normal NSP publication blocked by Windows file lock on northstar_audio.nsp while Player PID 1980 is running. No existing session closed, production EXEs not replaced. QA-only copied Ninja graph excludes archive publication; production build graph remains unmodified.
- Logs under out/build/qa/cinematic_v4_*.log.

## Open production gates
- Existing renderer has FP16 scene/bloom and RG16F motion vectors, but the cinematic UI pass is still after tone mapping. Real FP16 cinematic render graph and motion-vector/history blur not implemented.
- Camera remains shader-side (not editable ECS camera entity). Full authored camera track and actual physical A/V measurement remain open.
- Repeat profiling with isolated GPU, longer runs, per-pass GPU timestamps and presentation statistics.
- No commit or push.
