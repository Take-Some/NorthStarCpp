# NorthStar: Real Recorded Thunder and Finite-Speed Propagation

Date: 2026-11-23. Local working-tree changes, no commit/push.

## Source audio

`sharedAssets/audio/weather/thunder_field_cc0.nac` is a small, directly playable
one-track bank (`thunder_clap`, 48 kHz mono, 5.030 seconds, 482,872 decoded
PCM bytes). The source WAV is an actual CC0 field recording from BigSoundBank,
sound ID 3113, with provenance and SHA-256 in
`audio/weather/field_recordings_cc0.catalog.json`.
The six-track `field_recordings_cc0.nac` remains for other natural sounds.
Using the small one-track bank avoids decoding ~92 MB of unrelated rain/wind
samples every lightning event.

## Model

For a located strike `S=(sx,sy,sz)` and listener `L=(lx,ly,lz)`, in metres:

```text
r = sqrt((lx-sx)^2 + (ly-sy)^2 + (lz-sz)^2)
c_dry(T) = 331.3 * sqrt((273.15 + T_C) / 273.15)    [m/s]
c_effective = c_dry(T) + dot(windVelocity, normalize(L-S))
t_arrival = strike.worldSeconds + r / c_effective
```

The path-averaged wind adjustment is a first-order approximation, not raytraced
refraction. When no measured air temperature is available, `T=20 C` is an
**explicit default assumption** (~343.2 m/s), not fabricated weather data.
The native `SkyThunderAcoustics` and independent JS helper use this formula;
invalid/NaN coordinates and implausible velocities are rejected.

`SkyEnvironment` maintains an incrementing `lightning_strike.id`, an event
time and XYZ world coordinates. Once per natural 17-second storm lightning
cycle it registers a source location relative to the current observer.
Secondary flashes from the same electrical event are deduplicated.
`Sky.registerLightningStrike({x,y,z})` allows a game/physics system to
submit the **real hit position**, e.g. after a terrain/roof raycast.

`Sky.state()` exposes `worldSeconds`, `lightningStrike`, and
`listenerPosition`. The audio driver consumes new strike IDs exactly once
and schedules playback for the remaining *world-clock* flight time.
`SkyWeatherAudio.status().lastPropagation` exposes distance, speed and
calculated delay for inspection.

`SkyWeatherAudio` uses `Player.eye()` or `Camera.activeShot().position`
for listener position, and synchronizes `Sky.setObserver` and
`Audio.setListener`; where available, camera yaw/pitch establish the listener
basis. It passes `position: strike.position` to
`Audio.playVoice({asset:"audio/weather/thunder_field_cc0.nac",
clip:"thunder_clap",gain:0.24,spatialProfile:"long_range"})`.

Audio ABI-2 keeps the same structure layout, with an additional interpretation
of `spatial=2` for long-range environmental voices. The NorthStar native
mixer uses `1/(1 + distanceMeters/1000)` for these voices, instead of the
existing near-field `1/(1 + 0.08 * distanceMeters^2)`. This is a practical
low-cost audio-distance model; it is not measured atmospheric absorption.
Audio's native 8-argument NAC binding is validated and retains existing
4-/7-argument behavior.

No sound can be triggered without a valid strike position AND listener
position. A sky-wide flash with no registered source never causes a
locationless thunder recording. No procedural thunder synthesizer is used.

## QA passed

- `tests/sky_thunder_acoustics_smoke.cpp`: 1s at 343m, 10s at 3.43km,
  temperature/wind, invalid values, one event per multi-stroke cycle,
  authoritative manual hit coordinates, reset.
- `tests/thunder_propagation_smoke.cjs`: math/temperature/wind,
  1s/3s delayed playback, no duplicate IDs.
- `tests/weather_audio_recorded_smoke.cjs`: source-bound silence,
  real one-shot NAC, silent missing-bank fallback.
- `tests/audio_atmosphere_bridge_smoke.cjs`: JS/natively-typed 8-argument
  long-range voice request, listener XYZ and orientation.
- `tests/audio_thunder_long_range_smoke.cpp`: native 3km sound remains audible,
  near-field attenuation remains unchanged.
- Both touched native Player binding translation units compiled directly
  with the exact Ninja-generated C++ commands; the native audio provider
  `audio_northstar.dll` target linked successfully.
- `northstar-nac-packer verify`: one-track CC0 thunder NAC valid.
- SDK bootstrap recomposed from `manifest.json` and verified; Node syntax pass.

## Outstanding acceptance

1. A full updated Player binary and real interactive scene listening test
   are not confirmed by these unit/component tests.
2. **Updated 2026-11-24:** automatic strikes now start as unresolved candidates. The Player sky advance binding invokes `PhysicsScene::sweep_sphere()` vertically through actual Jolt scene collision and commits the returned impact height. Only resolved hits generate a visible branching bolt and spatial thunder. The viewport renderer adds the bolt mesh and a real point light at the contact. The Jolt integration smoke struck an elevated roof at Y=21.0498 m, not Y=0. Full in-game visual/audio acceptance is still pending an updated Player build.
3. Humidity, vertical atmospheric layering, temperature-by-altitude,
   sound refraction, obstruction/occlusion, atmospheric frequency absorption,
   distinct distant-roll soundscape and measured HRTF are not modeled yet.
4. Locationless preexisting wind/rain ambience is intentionally silent.
   Separate weather contact or vegetation emitter events must be connected
   before those field recordings are enabled automatically.

No upstream game code, assets or audio were copied for this feature.
