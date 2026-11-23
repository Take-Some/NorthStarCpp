# NorthStar Weather / Wind / Nature: Source Audit and Implementation

Date: 2026-11-23. Local changes, no commit/push.

## Source observations (reference only)

Inspected local reference directory `C:\Games\gta v source code\GTAV Source\src\dev_ng\game`:
- `game/wind.h`: the reference distinguishes global wind direction from spatial wind disturbances (downwash, explosions, spherical, hemispherical, thermal).
- `game/weather.h`: authored weather types contain separate wind, precipitation, lightning, fog and water-surface parameters, including wind-dependent water ripples and waves.
- `renderer/PlantsGrassRenderer.*`: grass rendering is a separate subsystem from the weather controller.

These are high-level architectural observations only. **No proprietary source code was copied into NorthStar.**

## Implemented: Shared world-space wind

- `sky_wind_disturbances.hpp` — original source models: `gust_front`, `radial_blast`, `vortex`, `downwash`, `thermal`. All use world XYZ coordinates, a common clock, smooth spatial falloff, optional duration, validation and deterministic sampling.
- `sky_wind.hpp` — `SkyWindFrame::at(x,y,z)` combines atmospheric wind and local sources; `SkyWindSample.y_mps` adds vertical velocity. Existing `at(x,z)` remains available for older clients.
- `sky_environment.hpp` — `configure_wind_sources()`, `clear_wind_sources()`, count and immutable source snapshots. Weather-disabled environments return calm unless explicitly enabled.
- `viewport_draw.cpp` — vegetation samples world XYZ (not only XZ). `foliage_wind.hpp` adds bounded secondary vertical flutter for flexible leaves/branches in updrafts and downwash, without moving rigid bark roots.
- `sky_wind_body_response.hpp` — relative-air-velocity drag using air density, projected area, mass, drag coefficient and exposure. Applies bounded impulses, never teleports bodies.
- `physics.hpp` / `host/physics.cpp` — opt-in `PhysicsScene::set_world_wind` and per-body `set_wind_body_response`. Physics forces are processed before the provider step, skip static bodies and possessed/Pawn bodies, and respect existing provider impulse limits. Generic dynamic props derive projected area from size if no profile was set.

## JavaScript and materials

- The `Sky` API supports `configureWindSources(sources)`, `clearWindSources()` and samples `yMps`; the existing `hurricane` preset is accepted by the JS façade.
- Native script bindings validate the source schema before installing local wind volumes, and propagate updated wind to the active editor preview physics world.
- `WindFoliageLab` continues to use the previously repaired YDR vertex streams and authored bark/branch/leaf wind strengths.

Example for a *newly rebuilt* Player:

```js
Sky.configure({ enabled: true, cloudSpeed: 0.13, windGustiness: 0.8 });
Sky.configureWindSources([
  {kind:"downwash", x:0, y:12, z:0, radiusM:18, speedMps:20,
   durationSeconds:0},
  {kind:"gust_front", x:-12, y:4, z:10, radiusM:35, speedMps:12,
   directionX:1, directionZ:0.2, durationSeconds:5}
]);
const velocity = Sky.windAt({x:0,y:2,z:0});
// xMps, yMps, zMps, speedMps, gustMultiplier
```

## QA

- `tests/sky_wind_interactions_smoke.cpp` checks calm weather, local jets, vertical falloff, vortex direction, downwash/thermals, event lifetime, immutable snapshots, and body drag limits.
- CMake target `northstarcpp_sky_wind_interactions_smoke` is registered with CTest.
- Existing `northstarcpp_foliage_wind_d3d12` and `northstarcpp_foliage_wind_vulkan` tests still validate animated foliage and stationary roots.
- `northstarcpp_physics_wind_entities` is a real Jolt regression: 45 simulation frames, dynamic debris shifts +3.39551 m relative to the windless reference, static geometry stays in place.

Run:
```powershell
cmake --build out/build --target northstarcpp_sky_wind_interactions_smoke northstarcpp_foliage_wind_gpu_smoke northstarcpp_physics_smoke -j 4
ctest --test-dir out/build -R 'northstarcpp_(sky_wind_interactions|foliage_wind|physics_wind_entities)' --output-on-failure
```

## Open acceptance work

- Full Player build is blocked by a missing unrelated `northstarcpp/environment_weather_audio.hpp` header in the current concurrent development tree. Do not treat an earlier Player binary as proof that new JS methods are live.
- Jolt dynamic-body motion is verified in a small isolated scene. A sustained multi-object scene with authored exposure/drag profiles, shelter, collision churn, 1% low FPS and real Player camera capture remains outstanding.
- No GPU compute foliage dispatch, branch-skeleton bending, tearing, uprooting, per-leaf aerodynamic cloth simulation, Jolt torque, shelter/occlusion raycasts, terrain wetness or ocean wave coupling was implemented in this patch. Those require separate data-driven profiles and A/B perf/visual tests.
- Profile dispatch currently scans active wind sources linearly per sample; a spatial hash/streaming index is desirable for very large counts.
