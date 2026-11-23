# NorthStar rain collision and surface effects integration — 2026-11-23

## Source audit
Inspected local `C:\Games\gta v source code\GTAV Source\src\dev_ng\game\game\weather.h`.
The reference weather architecture distinguishes drop, mist and ground GPU effects; rainfall, wind and ripple/water parameters are separate authorable channels. This audit is architectural only. No GTA source, textures or proprietary algorithms were copied into NorthStar.

## Existing assets verified
Available via NorthStar's own `sharedAssets/textures/vfx/weather/`:
- `rain_streak.rgba8`
- `rain_splash.rgba8`
- `puddle_ripple.rgba8`
- `wet_surface.rgba8`
Related atlas contains snow and fog visuals. The existing VFS weather atlas test passed.

## Implemented
1. In `vfx_domain_systems.hpp`, the weather spawner now places a bounded fraction of **rain** particles above recently confirmed local surface contacts, with upstream offsets accounting for horizontal wind. The particles do not spawn splashes based on these contacts alone; actual `ParticleSweep` from the selected physics provider must register a blocking hit. Without physics, particles time out normally and no fake splash is generated.
2. On a physics hit, impact position and actual surface normal feed the rain-splash particle. Splash visual motion now carries its independent `surface_normal` instead of falling velocity.
3. `viewport_weapon_fx_sprites.hpp` orients `rain_splash` sprites to the world-space contact normal using the already supported textured material batch. `puddle_ripple` remains ground-aligned and uses the existing weather texture atlas.
4. `sky_surface_accumulation.hpp` now exposes bounded camera-local iteration over persistent, world-anchored wet/snow cells. `EngineVfxSystem::visuals` renders additional wet patches for verified impact cells outside the five nearby camera probes. Current cells preserve the original drainage/evaporation behavior and vertical-floor separation.
5. World-space VFX wind accepts vertical `y_mps` and transports rain/snow particles along the same weather velocity interface.

## QA completed
- `northstarcpp_vfx_particle_collision` PASSED, with added tests for oriented splash normals, rain collisions, persistent wet patches outside probe points, and absence of fabricated impacts without physics.
- `northstarcpp_sky_surface_accumulation` PASSED.
- `northstarcpp_weapon_fx_sprite_batches` PASSED.
- `northstarcpp_sky_weather_vfs_atlases` PASSED.
- `northstarcpp_foliage_wind_d3d12` PASSED.
- `northstarcpp_foliage_wind_vulkan` PASSED.
Total six passed on the tested build.

## Pending / limitations
- Added `--rain-contacts` regression in `tests/physics_smoke.cpp` and CMake `northstarcpp_physics_rain_contacts` using a real static Jolt roof. **Unverified**, because Ninja repeatedly reported `failed recompaction: Permission denied` during CMake regeneration (concurrent build access). No attempt was made to kill other processes or delete shared build state.
- Full native Player build and live-frame visual acceptance remain unverified. An unrelated missing `northstarcpp/environment_weather_audio.hpp` header was previously reported in the same development tree.
- Real surface shading is currently an authored weather-patch overlay and persistent cell-state model, not completed deferred PBR wetness/G-buffer integration. Puddle geometry/flow, deep fluid simulation and collision with individual grass blades require separate work.
- Existing per-particle collider sweep is the authority. Trees and props must actually have blocking colliders; no fictitious tree-leaf collision is added.
- Rain particles beyond the relevant local/visible/physical simulation domain may expire without impacts for performance; the engine must not invent splashes where no collider exists.

## Retest command
```powershell
cmake --build out/build --target northstarcpp_physics_smoke -j 3
ctest --test-dir out/build -R 'northstarcpp_physics_rain_contacts|northstarcpp_vfx_particle_collision|northstarcpp_sky_surface_accumulation|northstarcpp_sky_weather_vfs_atlases|northstarcpp_weapon_fx_sprite_batches|northstarcpp_foliage_wind' --output-on-failure
```

Saved locally. No git commit or push.
