# NorthStarCpp — TimeCycle Production Foundation: Environment Volumes
Date: 2026-11-18

## Reference analysis
Based on the user-supplied `timecycle.zip` source:
- `TimeCycle.h/.cpp`: time keyframes, scripted/environment modifiers, localized box modifiers,
  interior and underwater condition paths, and separate update/render access.
- `TimeCycleConfig.h/.cpp`: parameter tables and authored modifiers.
- `TimeCycleAsyncQueryMgr` and `CalcAmbientScaleAsync`: deferred ambient queries.
- `TimeCycleDebug`: instrumentation and visualization controls.

Only architecture-level patterns were adopted. No original source was copied.

## Implemented
### Native Environment Volumes
- `modules/api/include/northstarcpp/sky_environment_volumes.hpp`
- `SkyEnvironmentVolume`: box/sphere region, center, half-extents/radius, kind
  (`weather`, `interior`, `underwater`), priority, influence strength,
  feather distance and complete six-channel atmospheric settings.
- Immutable sorted profile (<=256 volumes), strict validation, deterministic
  priority-order application; equal priority zones form a normalized
  weighted average before being composited over lower priority zones.
- Smooth signed-distance boundaries, allocation-free `sample()` and
  separate allocating `diagnose()` for editor-only visualization.
- `SkyEnvironment` samples at one view/world position, applying global TimeCycle
  first and local volumes after that. A single world simulation clock is retained.
- Both Player and Qt Editor GPU sky and scene lighting consume the same
  `SkySnapshot` values. Vulkan/D3D12 shader APIs were not forked.

### Authoring profile
- `modules/api/include/northstarcpp/sky_timecycle_profile.hpp`
- A bounded XML asset (<=128 KiB for VFS load), referenced via the
  `sky.timeCycleProfile` field in a scene `.sky.json` profile:
  `"timeCycleProfile": "timecycles/night_city.xml"`.
- The filename is a *relative VFS path inside project assets*:
  `<project>/assets/timecycles/night_city.xml`. Absolute, parent and
  unsupported extensions are rejected. Missing/malformed optional XML
  raises a warning while preserving the rest of the authored sky.
- Supports 0..64 time keys and 0..256 volumes; at least one must be present.
  All six channels (sunIntensity, moonIntensity, cloudCoverage, fogDensity,
  haze, starDensity) are required for each key/volume.
- The same loader is used in Player and Qt Editor.

Example:
```xml
<?xml version="1.0"?>
<timecycle version="1">
  <key hour="0" sunIntensity="0.05" moonIntensity="0.6"
       cloudCoverage="0.5" fogDensity="0.04" haze="0.4" starDensity="0.8"/>
  <key hour="12" sunIntensity="1.3" moonIntensity="0.1"
       cloudCoverage="0.3" fogDensity="0.01" haze="0.2" starDensity="0.1"/>
  <volume id="indoor_01" kind="interior" shape="box"
          x="0" y="3" z="0" hx="15" hy="5" hz="15"
          fade="2" strength="1" priority="20" enabled="true"
          sunIntensity="0.1" moonIntensity="0.1" cloudCoverage="0.15"
          fogDensity="0.08" haze="0.5" starDensity="0.05"/>
</timecycle>
```

### Qt Editor
In `Content Browser > Scene Sky`, use
`Edit TimeCycle / Environment Volumes`. The authoring dialog includes
a keyframe timeline, a tabular volume inspector, XML save validation,
a time scrubber (00:00–23:59), editable observer coordinates, current
effective light/fog/cloud values, active volume contributions and priority.
The profile is saved atomically as project XML. Save the parent Scene Sky
dialog to link the new profile to the scene.

### Tests and validation
- `northstarcpp_sky_environment_volumes_smoke` built and executed PASS:
  box/sphere, boundary feather, equal/high priority, observer snapshots,
  invalid duplicate rejection, XML parse, DTD rejection, reset.
- `northstarcpp_player` Windows executable built/linked.
- `northstarcpp_editor_qt` Windows executable built/linked, including new
  TimeCycle authoring dialog.
- A full GUI click-through, cross-provider visual comparison, 1% low,
  p95/p99 and actual Night City production district placement remain pending.

## Deliberate boundaries
- Environment volumes currently alter six atmospheric channels. Audio
  reverb, precipitation, wet surfaces and underwater post-FX are owned by
  their own subsystems and are **not** modified by this stage.
- The time debugger evaluates native atmosphere samples but is not a
  GPU render-preview scrubber while editing.
- World camera feeds current view position. Script state uses the most recent
  simulation pose; the draw pass corrects to final rendered camera pose.
- No asynchronous ambient sampling has been implemented. Spatial sampling
  is bounded (<=256 volumes) and allocation-free on the frame path.
- No release bump, commit/push, or replacement of production `dist`.
