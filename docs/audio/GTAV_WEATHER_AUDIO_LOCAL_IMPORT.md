# NorthStar — Local GTA V weather audio integration

## Source and rights

Source installation: `C:\Games\Grand Theft Auto V` (unchanged).
These recordings originate from Rockstar Games' GTA V and are **for local
development only**; an owned game copy does not grant redistribution rights.
Do not commit or distribute extracted AWC, WAV, keys, or the derived NAC.

The engine asset path `audio/weather/weather.nac` is a deliberately optional
local licensed asset. `tools/pack_nsp.py` excludes such NAC files from
redistributable engine NSP packages. To hear these sounds in an isolated
game, mount them under that project's `assets/audio/weather/weather.nac`.

## Extracted banks

- `x64/audio/sfx/RESIDENT.rpf`: `weather.awc`, `ambience.awc`
- `x64/audio/sfx/ONESHOT_AMBIENCE.rpf`: `thunder_roll_01..03.awc`, `lightning_strike_01..03.awc`
- `x64/audio/sfx/STREAMED_AMBIENCE.rpf`: `wind_farm.awc`
- `x64/audio/sfx/SCRIPT.rpf`: `exile_1_transition_wind.awc`

10 AWC banks produced 194 WAV streams. 88 selected streams are in the
verified `weather.nac` at
`engine/northstarcpp/resources/sharedAssets/audio/weather/weather.nac`.
Provenance and decoding audits are kept under `out/weather_audio_import`.
**The hashed `weather.awc` streams have not all been aurally classified.**
Their rain/wind roles are provisional.

## Developer workflows

```powershell
python tools/dev/convert_gtav_weather_banks.py
python tools/dev/install_gtav_weather_audio.py
node tests/weather_audio_smoke.cjs
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
python tests/weather_audio_native_smoke.py
```

Local keys are under `out/weather_audio_import/local_keys`; never log,
share or commit them. The source extract uses an audited RAGE CLI and RageKit
from their upstream authors. Tool installs stay outside the game directory.

## Engine runtime

`api/sky/weather_audio.js` exposes `SkyWeatherAudio`. It subscribes
to `Events.update`, reads the existing `Sky.state()` snapshot,
uses `Audio.playVoice`, reacts to wind/rain/lightning, stops ambient
voices, and handles missing private licensed content without crashing.
No duplicate simulation clock or backend-specific D3D12/Vulkan path is created.

The SDK manifest and generated bootstrap contain this service; an engine
Player binary must still be rebuilt to embed the new SDK code.

## Verification status

- AWC extraction and WAV decoding: PASS
- NAC pack and NEF8 verify: PASS, 88 tracks, 10,636,479 bytes
- Node JS weather scheduler/voice lifetime tests: PASS
- Native Player with temporary project-script injection of current
  `SkyWeatherAudio` and local NAC: PASS; wind/rain gains > 0, available=true
- Built-in production SDK startup without injection: NOT YET ACCEPTED
  (current Player binary embeds older JavaScript)
- Lightning timing on a real generated flash: pending deterministic native QA
- Aural identification, seamless loops and hurricane mix mastering: pending

At the time of validation, full Player build was blocked by a concurrent
asset-cooking interface mismatch: CMake invokes `pack_nsp.py --publish-groups`
but that local script does not accept `--publish-groups`.
Do not equate the working isolated native test with a production-ready build.
