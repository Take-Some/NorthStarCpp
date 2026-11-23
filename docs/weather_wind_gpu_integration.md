# Weather wind GPU integration (NorthStar 0.8 alpha)

## Implemented

- `SkyEnvironment` owns the authoritative monotonic, two-dimensional
  wind displacement (`wind_offset_x_m`, `wind_offset_z_m`).
  Weather changes, gusts and pause operate on the existing simulation clock.
- GPU Sky ABI **v2** extends `NorthStarGpuSkyUniforms` with
  `wind_world[4]`: {integrated X km, integrated Z km,
  sampled speed m/s, sampled gust multiplier}.
  Render API and module ABI versions both change; older v1 modules are
  intentionally rejected, avoiding out-of-bounds uniform reads.
- `Viewport::set_sky_environment` sends the uniform every frame.
  D3D12 copies it at SkyTint byte 128, moving cloud layer uniforms to
  byte 144 (total 240/256 bytes). Vulkan places it after the first six
  vec4s of the Sky UBO and before six vec4 cloud layer fields
  (112 + 96 = 208 bytes).
- Low, cirrus and anvil cloud HLSL/GLSL samples use the same integrated
  offsets in km, independent of the current frame rate. The legacy phase
  remains available for older deferred fallback paths.
- The CPU sky fallback advances cloud field UVs from the integrated X/Z
  wind, rather than pushing every cloud only in one direction.
- Cloud shadow advection uses the same X/Z offsets in deferred shading:
  D3D12 stores them in `pcss_cascade_lod.yz`; Vulkan's NS_CSM variant
  stores them in `shadow_data.pcss_cascade_lod.zw`.
  The no-CSM Vulkan path retains the legacy packed phase.
- `apply_weather_particle_frame` maps weather wind to
  `GpuFrame.time_wind.zw`, preserves the provider-owned clock, and freezes
  particle simulation on world pause.

## Validated

- GPU sky HLSL and GLSL standalone shader compilation via glslangValidator
- Deferred HLSL and deferred Vulkan GLSL with and without CSM
- D3D12 renderer C++ objects, Vulkan renderer, and Viewport compilation
- Sky Weather profiles/probes and world lighting smoke tests

## Remaining production work

1. **GPU particles:** hook `apply_weather_particle_frame` into actual
   Vulkan/D3D12 particle storage buffers, descriptor writes, dispatch
   and draw-indirect. The existing GPU particle shaders and dispatch planner
   alone do not prove running precipitation. Verify emitters, depth
   collisions and deterministic pause/resume on a game scene.
2. **Vegetation:** add an authored foliage flag and material vertex
   deformation. Never apply wind automatically to all rigid meshes.
   Test shared world positions and motion vectors for TAA/shadows.
3. **Non-CSM cloud shadows:** replace the legacy scalar phase with the
   world vector via a proper dedicated uniform (no lossy bit packing).
4. **Weather wetness:** bind world surface precipitation accumulation
   to the material GBuffer; add drainage, reflectance, roughness and
   puddle normals/SSR, with roof occlusion and dry-down.
5. **Atmosphere/timecycle:** hook sun/moon intensity, lightning and
   fog froxel history to one authoritative snapshot, avoiding
   separate renderer clocks. Test weather blends and history cuts.
6. **Visual QA:** compare D3D12 and Vulkan in an actual moving
   camera scene at 30/60/120 Hz and measure FPS, p95/p99 frame time,
   cloud shadow drift, precipitation alignment and GPU memory.

No GTA V source code was copied into NorthStar.
