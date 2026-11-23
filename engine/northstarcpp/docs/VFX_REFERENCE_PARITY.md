# NorthStarCpp VFX reference parity — 2026-11-20

## Reference input

`vfx(4).zip` contains 201 entries (~4 MiB unpacked): C++ headers/source,
PSC metadata and a few job descriptors from a Rockstar RAGE visual-effects
subsystem. It does **not** contain a complete, independently buildable renderer,
GPU shader library or finished particle/cloud texture atlas.
Its C++ modules depend on proprietary RAGE interfaces. No RAGE code was
copied into NorthStarCpp; the implementation is native and provider-independent.

## Reference architecture and NorthStar components

| Reference subsystem | Current NorthStar component | Result |
|---|---|---|
| clouds/CloudHat, Clouds | GPU `sky/atmosphere.hlsl` and `.glsl`, sky weather/timecycle | Volumetric density, high cirrus, convective anvil, smooth weather transitions; GPU regression checked |
| clouds/CloudHatSettings | `SkyEnvironment`, `SkyWeatherDirector` | Timecycle, cloud coverage and wind advection; separate authored cloud-hat layer registry still pending |
| gpuparticles/PtFxGPUManager, PtFxGPUSystems | `EngineVfxSystem`, Materials V2 particle sprites | Budgeted CPU fallback with deterministic wind/drag/turbulence; **GPU compute particle simulation still pending** |
| particles/PtFxManager, PtFxCollision | `ParticlePool`, weapon VFX sprite pipeline, physics contacts | Bounded lifetime and emission; gravity/linear drag integrate analytically; CPU Jolt swept-volume collision now integrated; full GPU collision/depth pipeline pending |
| misc/FogVolume | sky atmospheric fog, weather mist sprites | Global height/atmosphere support; **bounded 3D local fog volumes pending** |
| misc/Puddles, VfxRipple | `WeatherSurfaceAccumulation`, surface contacts / ripple sprites | Native wetness/ripple contacts; projected refraction and fluid simulation pending |
| systems/VfxWeather | Sky weather presets / VFX weather crossfade | Mixed rain/snow and wind; no duplicated JS weather clock |
| misc/Coronas / LensFlare | renderer PostFX/HDR | Further reference comparison and per-light QA pending |

## Native changes in this tranche

- Added deterministic spatial wind advection and per-particle turbulence.
- Added explicit default zero vectors for particles and environmental flow.
- Replaced damped gravity's mixed integration with a time-step-stable
  closed-form linear drag + gravity solution.
- Added born/expiry opacity envelopes, size growth/shrinkage curves,
  and kind-dependent tint for smoke, flame, spark, dust, rain and mist.
- Added an altitude-bounded, weather-advected convective storm-anvil
  density component to **both** GPU sky implementations; no descriptor
  layout or public ABI changes.
- Regenerated the embedded shader sources from canonical VFS shader files.
- Added deterministic wind/budget/gravity regression assertions in
  `tests/vfx_domain_systems_smoke.cpp`.

## Verification

- GNU GCC 16.2.0: `northstarcpp_vfx_domain_systems_smoke` compiled/linked.
- CTest `northstarcpp_vfx_domain_systems`: PASS.
- CTest `northstarcpp_sky_gpu_d3d12_warp`: PASS.
- CTest `northstarcpp_sky_gpu_vulkan_hardware`: PASS.
- GPU performance / visual A/B parity **not measured**; smoke passing is
  not equivalent to shipping-quality image or performance verification.

## 2026-11-20 GPU VFX2 + authored world assets

### Implemented and QA-confirmed

- `modules/render/shared/vfx/gpu_particles.hpp`: unified 64-byte particle,
  64-byte emitter and 128-byte frame ABI; 16-byte indirect-draw argument.
  Hard per-frame limits, fixed emitter IDs and fractional emission accounting.
- `sharedAssets/shaders/vfx/particle_simulate.hlsl` and
  `particle_simulate.comp`: three matching compute passes
  `Simulate -> Emit -> FinalizeIndirect`. Age expiry, weather-driven
  wind/turbulence, drag/gravity, optional ground/depth collision,
  atomic compacted output, dead indices and GPU-generated draw arguments.
- **Actual GPU D3D12 and Vulkan tests**: create real GPU resources/pipelines,
  execute all three passes, wait for GPU completion and validate readback
  including one expired particle, two emitted particles, compacted alive
  count and indirect draw arguments.
- Standalone common-contract test validates rates, bounds, binary layouts and
  three HLSL CS 5.0 entrypoints and depth-aware soft-particle VS/PS 5.0.
  Three Vulkan compute and two Vulkan graphics SPIR-V variants compile.
  Soft-particle shaders are not yet connected to Player draw passes.
- XML `*.nptfx` sample at `sharedAssets/particles/gpu_smoke.nptfx`,
  bounded safe parser in `gpu_particle_assets.hpp`, tested with planner.
- `SkyCloudProfile` with three authored bands (low, cirrus, anvil),
  data validation, sample `sharedAssets/clouds/urban_storm.xml`,
  `cloudProfile` VFS key and loader integration into SkyEnvironment,
  Editor and Viewport. Sampling uses the **existing world clock**. At present
  only aggregated authored coverage and convective anvil reach GPU sky v1;
  independent band heights/winds **not yet sent to the GPU shaders**.
- `SkyEnvironmentVolumes` supports an isolated `Fog` type in TimeCycle
  XML. It feathers spatial density without changing sky sun, clouds or
  precipitation. Sample `sharedAssets/timecycles/local_fog_demo.xml`.
  This is **observer-relative fog-density sampling**, not a froxel-based
  ray-marched local fog renderer.

### Project wiring (source assets, not new engine clocks)

A project may select the reusable authored assets through its ordinary sky
configuration:

```json
{
  "sky": {
    "mode": "procedural",
    "cloudProfile": "clouds/urban_storm.xml",
    "timeCycleProfile": "timecycles/local_fog_demo.xml"
  }
}
```

The project VFS / sharedAssets fallback must expose these files. The loader
uses `project_sky::load` in the same Editor/Viewport bootstrap and keeps
validation and fallback in the original sky provider. Cloud bands are
represented individually in `SkySnapshot`; GPU sky ABI v1 currently
receives **only aggregate coverage/convective clouds**, not independent
altitude/wind/scattering values.

### New CTest targets

`northstarcpp_gpu_particle_contract`,
`northstarcpp_gpu_particle_assets`,
`northstarcpp_gpu_particle_v2_d3d12`,
`northstarcpp_gpu_particle_v2_vulkan`,
`northstarcpp_sky_cloud_profile`,
`northstarcpp_sky_fog_volume`.

Hardware GPU VFX tests **do not issue a draw inside the game scene**:
compute indirect arguments are created and checked with GPU readback.
The graphics renderers are not yet wired to dispatch this v2 pipeline from
Player, nor to issue `ExecuteIndirect/vkCmdDrawIndirect` in the frame graph.
Depth collision is supported in shader source but disabled with
`NS_GPU_DISABLE_DEPTH` in the current headless GPU acceptance tests because
there is no authored scene-depth attachment. The preexisting 48-byte legacy
GPU VFX compute QA is intentionally retained separately until its migration.
No full game-scene parity or performance gain is claimed.

## 2026-11-23 CPU Jolt particle CCD

The CPU ParticlePool now sweeps rain, snow, sparks, dust, smoke and flame over each frame against the PhysicsScene (terrain, roofs, static and dynamic colliders). Actual rain impacts create splash/ripple effects; the earlier random sample-based splash generator was removed. Jolt game-scene QA reported 849 collision events with 258 active particles in AbbyPistolDemo. Standalone CCD QA covers floor/roof/wall, fast rain, bounce, slide, and no imaginary ground. GPU VFX2 depth collision remains a separate, not-yet-integrated Render Graph task; no full GPU parity is claimed.

## Remaining production gates

1. GPU compute simulation and structured append/consume buffers (alive/dead
   lists, indirect draw, async compute barriers, and capped emitter budgets)
   with a matching Vulkan and D3D12 extension contract.
2. `*.nptfx` authored XML emitter graphs and hot-reload/Asset Browser
   preview, without copying RAGE metadata layouts.
3. Depth-aware soft-particle composition, distortion, sorting and collision
   primitives shared by all render providers.
4. A cloud profile/layer authoring system with altitude masks, per-layer wind,
   transition sequencing, double-buffered state and artist-friendly QA.
5. Local fog volumes, screen-space precipitation interactions, and per-weather
   wet surface/ripple material pass.
6. Identical scene captures in both backends with luminance/histogram/SSIM
   comparisons, 1% low FPS, GPU timestamps, VRAM/CPU telemetry, and stability
   checks over day-night and weather transitions.

Do not mark full RAGE visual parity as complete until these gates have evidence.
No MSVC or Visual Studio is required; GNU GCC/MinGW-w64 remains the toolchain.
