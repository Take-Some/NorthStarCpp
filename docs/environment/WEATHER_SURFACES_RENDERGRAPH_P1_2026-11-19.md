# NorthStarCpp 0.7.2 — Weather Surfaces and Atmospheric Rendering P1
Date: 2026-11-19
Baseline: docs/WEATHER_VFX_VFX3_REFERENCE_2026-11-19.md

## Intent
Close the gap between procedural rain/snow visuals and environment state with
world-anchored accumulation, validated height-fog transport, and testable
GPU collision/cloud-shadow stages. Changes are original NorthStar code and
independent procedurally authored textures, not assets imported from GTA V.

## Delivered, connected to the existing runtime source
- API sky_surface_accumulation.hpp: 2 m world-anchored cells, separate stacked
  floors, up to 8192 resident cells. Wetness and pooled water (0-15 mm),
  snow cover (0-50 cm), climate-dependent evaporation/melting, slope drainage,
  shelter exposure and material roughness/albedo response factors.
- EngineVfxSystem: world-space accumulation, smoothed independent rain/snow
  rate, weather surface contact integration, reset on VFX-world disposal,
  up to five camera-local wet/snow preview patches, bounded material budget.
  No second gameplay/physics world or duplicate weather clock.
- Runtime frame loop: one weather-surface climate feed on EVERY frame,
  including clear weather, so past snowfall can thaw and wet ground can dry.
  Current temperature is a simple inferred value because no authored
  per-volume temperature system exists yet.
- Two NEW ORIGINAL textures: wet_surface and snow_ground, in the shared
  weather atlas directory. Generator:
  tools/generate_weather_vfx_assets.py. Seven weather atlases, each 576x96
  RGBA8 with PNG previews and reproducible bytes. Fourteen Materials V2
  transparent particle categories, with flat-ground snow/wet patch geometry.

## Delivered, already represented in actual D3D12/Vulkan shader sources
- render/shared/height_fog.hpp
- render/shared/deferred_hlsl.hpp
- render/vulkan/deferred_resolve.frag

The old trapezoidal mean of start/end exponential air densities was replaced
with the exact Beer-Lambert height integral along each world-space camera ray.
This reduces over-fogging of tall buildings and height differences without
adding a new G-buffer, GPU texture or ray-march loop. D3D12 HLSL and Vulkan
GLSL fragment sources compile successfully.

## Delivered, foundation only — NOT yet dispatched by GPU Render Graph
- render/shared/vfx_particles_depth_collision.comp
- render/shared/vfx_particles_depth_collision.hlsl

Both compute kernels consume a 48-byte particle state and current opaque depth;
they reconstruct collision position/normal using inverse VP and adjacent depth
texels, reject invalid/out-of-screen/disoccluded samples and apply a bounded
restitution impulse. They require provider-owned persistent GPU buffers, depth
barriers, stage ordering after opaque depth, camera matrix upload and separate
rendering of results before they can be used. Compilation tests are PASS, actual
GPU dispatch/particle interactions are NOT accepted.

- render/shared/weather_world_lighting.hpp

Deterministic projected world-space cloud transmittance with 2x2 PCF and
continuous wind displacement, plus bounded height-dependent fog transport with
Henyey-Greenstein anisotropy. The CPU reference has its own regression. It is
NOT yet connected to a provider cloud-shadow map, world material lighting or
froxel fog pass. Do not claim GPU cloud shadows on buildings from this file.

## Verification
CMake configured out/q7 successfully after adding named test targets.
6/6 PASS through CTest:
- northstarcpp_weather_world_lighting
- northstarcpp_weather_height_fog
- northstarcpp_sky_gpu_uniform_d3d12_hardware
- northstarcpp_sky_gpu_uniform_vulkan_hardware
- northstarcpp_sky_weather_depth_shader_compilation
- northstarcpp_sky_weather_deferred_fog_compilation

The D3D12/Vulkan GPU-sky tests executed with the currently available provider
binaries; they do not prove the newly changed fog shader was rebuilt/deployed.
The new HLSL/GLSL compute and deferred fog sources compile to DXBC/SPIR-V.

Additional direct QA (isolated from the continuously changing shared NSP):
- sky_surface_accumulation_smoke.cpp built/ran PASS, including 8192-cell
  budget, rain accumulation, evaporation, snow, melting, stacked floors,
  lifetime/reset and VFX surface preview output.
- sky_weather_vfs_atlases_smoke.cpp built/ran PASS with seven exact VFS-loaded
  texture matches against the renderer's in-memory atlas bytes.
- weather_world_lighting_smoke.cpp built/ran PASS.
- sky_weather_height_fog_smoke.cpp built/ran PASS.
- Player window.cpp and Viewport viewport_draw.cpp syntax-only compilation
  passed using actual generated CMake compiler flags.
- tools/generate_weather_vfx_assets.py --verify: 7/7 PASS.
- git diff --check on affected tracked files: PASS.

## Known integration blocker
Concurrent unrelated modifications to vehicle/traffic source assets caused
CMake source GLOB changes, repeated full dependency rebuilds and asset-registry
identity validation failures. A whole Player/Qt Editor relink was not completed
for this change set, and the currently present EXE must not be treated as a
new Weather P1 production build. A directly linked VFX sprite test against an
old runtime archive crashed because the EngineVfxSystem layout had changed;
no updated runtime build is yet accepted. No production dist replacement.

## Missing production functionality
- Material-instance and G-buffer bindings for per-surface wetness, puddle masks
  and snow-cover PBR shading. Current scene surfaces get preview alpha overlays
  plus neutral roughness/albedo response values, NOT physically correct
  screen-space reflections or water collection.
- Full world-streamed weather persistence and authored surface porosity/height.
- D3D12/Vulkan depth collision compute dispatch, resource barriers and
  GPU-resident particle rendering; compiled shaders are only a contract.
- GPU world-space cloud shadow sampling and cascade/CSM interaction in deferred
  material lighting; existing world shadow is CPU reference only.
- GPU froxel temporal history, phase-function lighting, deep volumetric fog
  occlusion and temporal disocclusion masks. Deferred height fog is exact
  analytic atmospheric perspective, not full multi-scattering fog.
- Night City visual capture at clear/overcast/rain/snow/storm plus indoor/
  outdoor shelter, vehicle roof, all terrain levels, and p95/p99 GPU and
  CPU profiling. No visual parity with GTA V is claimed.

## Source ownership
No Rockstar assets, scripts or binaries were copied. Existing locally
installed GTA V and attached vfx(3).zip were used for architecture reference,
not source extraction into the redistributable NorthStar asset pack.

No commit, push, or production deployment performed.
