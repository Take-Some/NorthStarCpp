# Recorded weather audio (local NorthStar development)

## Redistributable CC0 field recordings (2026-11-23)

`field_recordings_cc0.nac` is a **separate verified native NAC bank** with
six actual outdoor field recordings from BigSoundBank/LaSonotheque (Joseph
SARDIN and collaborators). The source pages state CC0 and allow commercial
reuse, including games. This bank is not a GTA V/GTA VI extraction and
contains no synthesized noise.

Tracks: `rain_concrete`, `rain_puddle`, `rain_terrace`,
`storm_rain_thunder`, `thunder_clap`, `wind_tall_grass`.
Full source URLs, attribution, WAV SHA-256, audio formats, and source-bound
trigger rules: `field_recordings_cc0.catalog.json`. Native packer
verification: kind=12, schema=1, entries=6, decoded_bytes=92,479,928.
Source WAV files are kept under
`C:/Users/Kayla/Documents/NorthStar/Tools/tmp/weather_field_recordings_20261123/`.

```powershell
C:/Users/Kayla/Documents/NorthStar/Tools/northstar-nac-packer.exe verify --input engine/northstarcpp/resources/sharedAssets/audio/weather/field_recordings_cc0.nac
C:/Users/Kayla/Documents/NorthStar/Tools/northstar-nac-packer.exe inspect --input engine/northstarcpp/resources/sharedAssets/audio/weather/field_recordings_cc0.nac
```

A separate small bank `thunder_field_cc0.nac` (one mono track,
`thunder_clap`, 482,872 decoded bytes) is used automatically by
`SkyWeatherAudio` for unique located lightning strikes. The native
`SkyThunderAcoustics` calculation delays playback by 3D distance divided
by temperature-adjusted sound speed (with a first-order wind correction).
The native audio mixer supports a distinct kilometre-scale attenuation
profile for atmospheric sources, and synchronizes the listening position.

The full six-recording bank is staged in the VFS root but **not yet automatically selected by**
`SkyWeatherAudio`. This is intentional: weather, surface and grass entity
events must be the actual emitters. `wind_tall_grass` should never play
without a grass entity; `rain_puddle` requires a real water/puddle contact;
`thunder_clap` must follow actual lightning. The stereo storm bed already
contains thunder, so mixing a second clap automatically is not valid.
The current repository `.gitignore` still excludes `audio/weather/*.nac`,
including this newly-created bank; making a CC0 bank part of distributable
NSP requires a separate explicit allowlist update.

## Legacy local GTA V weather banks

The primary weather bank is `audio/weather/weather.nac` (88 original GTA V
audio streams), with separate `thunder.nac` (3) and `lightning.nac` (10).
The main bank combines source recordings from weather, wind, thunder and
lightning AWC archives. Exact clip IDs, durations and SHA-256 are indexed in
`catalog.json`. The original 70 weather hash IDs have no fully validated
semantic mapping; those source names must not be treated as labeled sounds.

`api/sky/weather_audio.js` is the default SkyEnvironment-driven driver.
Legacy clip definitions remain available, but locationless wind/rain
ambience is now intentionally silent until a concrete foliage/surface emitter
provides its world position. The CC0 thunder strike path uses spatial playback
with finite-speed propagation, while the old implementation provided ~1.2s crossfades and
low ambient levels. Lightning events trigger recorded strikes and rolling
thunder. The native procedural rain/wind/thunder generator is no longer called
by the game frame loop. A missing game sound bank causes silence instead of
synthetic noise. Underwater audio filtering still works on the native mixer.

These are local, third-party copyrighted GTA V audio assets: they must not
be committed, distributed or included in public NSP releases without
appropriate permission. The development VFS mounts the physical sharedAssets
folder, and the packager deliberately excludes `audio/weather/*.nac`.

## Validation

```powershell
node tests/weather_audio_recorded_smoke.cjs
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
$env:NORTHSTARCPP_QA_SHARED_WEATHER_ONLY="1"
python tests/weather_audio_native_smoke.py
```

The last test uses the actual locally mounted sharedAssets bank, with no
copy into the project. It must report `windPlaying: true`,
`rainPlaying: true` and `proceduralNoise: false`. Speaker listening tests
are still needed for final loudness and sound-character approval.
