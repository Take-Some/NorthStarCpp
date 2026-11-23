# NorthStarCpp — Cyberpunk performance QA (2026-11-21)

Existing benchmark: Projects/CyberpunkRendererBenchmark/official_benchmark.nscn,
now 16,754 entities. D3D12 on Quadro RTX 4000; local source changes only.

## Changes
- Jolt caches immutable static-body poses. Moving/kinematic bodies use Jolt;
  rebase and rollback update cached positions. Collisions are unchanged.
- Flecs no longer writes unchanged authored position components every tick.
- Viewport no longer reserves UINT32_MAX objects at startup; reserve 1,024
  and grow, fixing bad_alloc in both D3D12 and Vulkan.
- CPU native YDR/YDD frustum prepass uses conservative real mesh bounds and
  camera FOV + 20 degrees. Near-plane intersections remain visible.
- Player static material cache reuses transforms with packed numeric keys.
  Retained <=80 MiB; larger cache did not reliably improve FPS.

## Measured
Before: Physics p50 60.84ms; Jolt pose readback sampled 60.5ms.
After: Physics p50 0.80ms; pose readback sampled 0.22ms.
CPU frame p50 295.47ms -> 209.43ms; GPU p50 36.52ms -> 30.05ms.
Mean FPS 2.01 -> 2.87 including multi-second early loading stalls.
These are single short 60-frame diagnostic runs, not controlled A/B.

Smaller El Coyote scene, 120 frames: CPU p50 30.87ms, GPU p50 9.89ms,
median frame interval 31.24ms, mean 11.77 FPS with startup hitch.

Jolt physics, streaming/camera, rebase and frustum CPU smoke tests passed.
D3D12/Vulkan Player smoke tests passed. Player built in out/build.
JSON profiles and logs are in out/qa/cyberpunk_streaming/.

## Remaining
Large map still CPU renderer-bound: ~168ms rendering p50, >80ms native
model processing on sampled late frames. Required next phase is extending
persistent indexed GPU meshes and material-compatible instancing, GPU-driven
visibility, and asynchronous fence-safe uploads. No full FPS acceptance,
GPU image-parity, production dist replacement, commit or push.
