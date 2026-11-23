# Weather & VFX integration — 23 November 2026

## Scope
Follow-up to Weather Sky ABI v2 and the spatial wind field.
Workspace: NorthStarCpp 0.8.0-alpha. All changes are local, without commit,
push or replacement of the production binaries outside out/build.

## Production runtime connection completed
- `EngineVfxSystem::weather_wind(SkyWindSample)` accepts a validated
  world-space X/Z wind vector in metres per second. The legacy scalar overload
  remains for compatibility.
- The Player frame loop now forwards `SkyEnvironment::snapshot().wind`,
  instead of deriving a fixed (+X,+Z) vector from `cloud_speed`.
  CPU precipitation and existing Vulkan/D3D12 cloud GPU uniforms therefore
  consume the same directional gust source and world simulation clock.
- `WeatherSurfaceAccumulation` now models wind-dependent evaporation,
  bounded by 0..40 m/s and retaining drainage, sunlight and temperature.
  The existing wet/snow VFX remains a sprite overlay; it is NOT yet a
  per-pixel GBuffer PBR modification.

## GPU particle execution
- Created `tests/gpu_particle_dispatch_warp_smoke.cpp` and its Windows CMake
  target. It directly compiles the canonical 64-byte particle HLSL compute
  shader and runs D3D12 WARP with an actual compute queue, UAV resources,
  counters, a fence and readback.
- The test checks rain particle time integration, X/Z wind displacement and
  the existing ground-plane collision response.
- Existing D3D12 and Vulkan VFX2 tests also cover multiple GPU compute stages
  and GPU-generated indirect drawing of a test particle scene.
- These are isolated GPU validation harnesses, not a mounted production
  particle Render Graph. Scene-depth collision, descriptors and dispatch
  ordering in the Player still need implementation and GPU capture QA.

## Explicit foliage GPU shading contract
- Added `render/shared/weather/foliage_wind.hpp` as a deterministic
  provider-neutral reference, with authored flexibility/stiffness,
  crown height, anchored root, and bounded maximum bend.
- Added shader assets `shaders/weather/foliage_wind.hlsl` and
  `foliage_wind.vert`. They compile as GPU vertex shaders.
- The draw pipeline must explicitly opt in foliage meshes, provide a
  per-vertex flex mask, supply the current and previous wind uniforms,
  and apply deformation consistently in depth/shadow/motion-vector passes.
  This connection is NOT complete; ordinary rigid meshes remain untouched.

## Acceptance evidence
- `northstarcpp_vfx_domain_systems_smoke`: PASS for directed VFX wind,
  frozen root/masked foliage reference, legacy weather and particle physics.
- `northstarcpp_sky_surface_accumulation_smoke`: PASS, including wind drying.
- glslangValidator HLSL/GLSL foliage vertex shader compilation: PASS.
- `northstarcpp_gpu_particle_dispatch_warp`: PASS.
- `northstarcpp_gpu_particle_v2_d3d12`: PASS.
- `northstarcpp_gpu_particle_v2_vulkan`: PASS.
- Player build after vector VFX change: PASS.
- The Night City traversal smoke compiled, but runtime acceptance is BLOCKED:
  `../Projects/KaylaNightCity/main.nscn` is absent from this checkout.

## Remaining P0/P1/P2
P0:
1. Connect VFX2 particle buffers (including ping-pong, reset, emission and
   indirect draw) to the actual D3D12 and Vulkan Player frame graphs.
2. After opaque depth, insert collision compute with per-provider barriers,
   depth reconstruction and lifetime-safe GPU resource management.
3. Connect foliage opt-in, authored vertex masks and prior/current deformation
   to main material, CSM and TAA motion-vector passes.

P1:
4. Add an explicit world-surface sample interface to the material system;
   feed the world-anchored wet/puddle/snow state into GBuffer material
   roughness/albedo/normal (not just decal overlays).
5. Build puddle SSR/reflection and horizon-aware occlusion, light scattering
   through storm clouds, and froxel fog with temporal rejection.
6. Invalidate volumetric/TAA/exposure histories on discontinuous timecycle
   jumps while blending authored weather modifiers continuously.

P2:
7. Run a single real scene at the same camera trajectory and scene content
   on both D3D12 and Vulkan: CPU/GPU timestamps, p95/p99, FPS/1% low,
   draw/dispatch counts, transient GPU allocations, shader compilation
   stutters and screenshot regression. Smoke-test wall times are not GPU
   frame timings. Do not claim a performance gain without this A/B run.

No third-party GTA V source code was copied.
