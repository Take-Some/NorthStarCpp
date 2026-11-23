# NorthStar — causal, scene-owned spatial sound
Date: 2026-11-23

## Engine invariant

A 3D sound must have a real world emitter (entity, visible surface, physical
contact, weather interaction or simulated mechanical motion). **A weather
parameter is not a sound source by itself.** An ambient stereo loop may be
appropriate for explicitly authored non-spatial UI/music, but cannot stand in
for spatial foliage, rain impact, vehicle or collision sounds.

Sound production is driven by scene facts:
`cause -> loaded visible source -> sound design/synthesis -> 3D emitter -> listener`.
If the cause/source disappears, its voice stops. Audio providers remain
responsible for realtime output; do not run a second audio clock.

## Implemented in this change

- `scene_foliage_audio.hpp`: source selection from currently loaded scene
  entities with explicit tree model references; checks visibility and layer,
  a positive canopy scale and actual AssetStore dictionary existence.
- The shared `SkyWindFrame` provides the wind vector/speed at each *tree
  crown*, not just the player or a global wind-strength number.
- No tree or no wind (under ~0.9 m/s) means no foliage voice. Different
  tree IDs receive distinct but deterministic synthesized leaf PCM.
- Each audible tree gets an ABI-2 mono 48 kHz 3D looping voice at the canopy
  world position, with gain driven by local wind. Per-frame transforms follow
  moving trees. Out-of-range/hidden/deleted/streamed-out trees are stopped.
  24 nearest voices are selected for an acoustic LOD budget; the number of
  scene objects is unlimited.
- Active scene is `preview->scene()`, and the listener is
  `SkyEnvironment.observer()` for non-FPS scenes, with FPS listener
  orientation retained from the existing Player camera.
- The JavaScript `SkyWeatherAudio` provider no longer plays a locationless
  globally-looping wind recording. It remains responsible for genuine
  precipitation/lightning weather events pending spatial emitter conversion.
- Script playback teardown stops all native foliage voices before the audio
  provider is destroyed.

## Acceptance

The new `northstarcpp_scene_foliage_audio_smoke` test passes:
- An empty scene produces zero voices, even in a strong wind.
- An object merely named 'tree' is silent.
- Missing mesh reference is silent when verified against AssetStore.
- Present tree under strong wind creates exactly one 3D source.
- Per-tree synthesis is deterministic but independent between tree IDs.
- Tree movement updates spatial source rather than restarting it.
- Zero wind, hidden object, hidden layer, unloaded/deleted object and distant
  object do not retain voices.
- Player's `window.cpp.obj` compiled successfully with the integration.
- `node --check` on updated bootstrap.js passed.

## Incomplete / next architectural work

This is **the first engine-native causal foliage implementation**, not a claim
that every existing engine sound now meets the policy:
1. Drive all vegetation audio through actual *leaf-bearing material or
   procedural foliage instance* geometry. This initial version uses a
   conservative tree-asset namespace; bare trunks and renderer-generated
   vegetation still require authoritative canopy detection.
2. Convert recorded, listener-centred rain/weather ambience to spatial
   emitters from real rain/snow **surface impacts** (roof/soil/leaves/windows),
   plus world-space lightning strike positions and delayed thunder.
3. Bind footsteps to physics contact materials, weapons to weapon actor
   muzzle/ejection, engines to real vehicle components and collisions to
   Jolt contact events; disable ambiguous, orphaned global playback.
4. Add material-dependent leaf spectrum, branches creaking under elastic load,
   occlusion using physics rays, portals/reverb zones, Doppler and HRTF.
5. Add true-world regression (spawn/remove/stream tree while camera moves)
   and provider output recording tests for both Vulkan and D3D12-backed games.

The full Player executable relink was temporarily blocked by a separate
`render_d3d12.dll` Permission denied (DLL in use); native Player translation
unit and the scene audio smoke compiled. No commit or push was made.
