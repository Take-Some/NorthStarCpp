# RPF9 Weather Profiles — Local Source Audit and NorthStar Import

Date: 2026-11-23. No commit, no push.

## Scope and provenance

Source: user-provided `C:\Games\GTA6.Xbox.v1.0.2.1`, MicrosoftGame.Config declares Xbox package 1.0.2.1.

Archives are RPF9 (magic 0x52504639); encrypted TOCs prevent ordinary rage-cli from listing them. An independent GPLv3 tool, SixNG (https://github.com/holdmysocks/SixNG), was cloned and built in `C:\Users\Kayla\Documents\NorthStar\Tools\third_party\SixNG`, with the `sixng-cli` no-default-features (Opus decode disabled) Rust release target. Extractor works by carving candidate streams; it does NOT decrypt TOC.

The `common.rpf` index contains 225 discovered entries; 208 XML entries were exported, without extraction errors, under `Tools\third_party\SixNG\work\weather-reference\`.

Recovered source: `raw/common/unnamed_207000.xml`, XML root `CContentsOfWeatherXmlFile`, original resource `common.rpf@207000`. It contains 25 authored `WeatherTypeDatas` entries with wind min/max, gust chance, gust speed/duration/envelopes, rain/snow/fog, cloud selectors, ripple parameters, ocean wave parameters, and wetness accumulation fields. References to other timecycle XMLs do not mean those linked assets have been resolved or imported.

Selected unmodified source values:
| Original name | Rain | WindMin | WindMax | WindGustsSpeedMax |
|---|---:|---:|---:|---:|
| DRIZZLE | 0.4 | 0.5 | 1 | 10 |
| Rain | 0.6 | 5.5 | 8 | 20 |
| THUNDER | 0 | 0.5 | 2 | 20 |
| THUNDERSTORM | 1 | 13.5 | 16 | 20 |
| HURRICANE | 0.8 | 26 | 32 | 20 |
| Shower | 0.2 | 1 | 2.3 | 3 |
| HAIL | 0.3 | 0.5 | 1.5 | 7 |

Numbers above are exact game-authored values, **not real-world meteorological observations**. Source units for wind are unverified; do NOT report those numeric wind values as m/s without qualification.

## Artifact locations

- Reproducible importer: `NorthStarCpp/tools/import_rpf9_weather.py`; validates the original XML root and imports raw source fields verbatim into `northstar.rpf9.weather-reference.v1` JSON with SHA-256 of the source.
- Staged local JSON: `Tools/third_party/SixNG/work/northstar-weather/weather_profiles.json`.
- `WindFoliageLab/assets/weather/rpf9_profiles.json` is the local project VFS asset and is explicitly excluded from Git by `WindFoliageLab/.gitignore`. Do not publish, commit, or redistribute the underlying game-authored values/assets.

Reproducible conversion:
```powershell
python .\tools\import_rpf9_weather.py --source 'C:\Users\Kayla\Documents\NorthStar\Tools\third_party\SixNG\work\weather-reference\raw\common\unnamed_207000.xml' --output 'C:\Users\Kayla\Documents\NorthStar\Projects\WindFoliageLab\assets\weather\rpf9_profiles.json'
```

## Engine integration

- `SkyWeatherDirector::configure_authored_profiles`: bounded, validated runtime weather registry keyed by `rpf9/<slug>`.
- `SkyEnvironment::configure_weather_profiles`: publishes authored values to the world weather state without a duplicate clock.
- Native `engine.render.sky.importWeatherProfiles(vfsPath)`: loads a schema-validated project asset through `script_assets->read`, validates numeric ranges, registers NorthStar adapters. Restricts input to relative VFS paths.
- JS `Sky.importWeatherProfiles("weather/rpf9_profiles.json")` followed by `Sky.setWeatherPreset("rpf9/rain")` or `Sky.setWeatherPreset("rpf9/hurricane")`.
- `WindFoliageLab` adds keys 6 (drizzle), 7 (rain) and 8 (thunderstorm); key 5 selects hurricane via the authored catalog. If missing/unavailable, built-in presets are used as a fallback.

### Adaptation is not original raw format

The raw JSON retains original numbers and all serializable weather fields. NorthStar's existing `SkyWeatherValues` has a different schema. At the script boundary, **our own preview adapter** derives: normalized wind = mean(raw WindMin,WindMax)/220, with 40/220 cap; cloud coverage = 1 - clamp(raw Sun); authored Rain, Snow and Fog map numerically to respective bounded NorthStar values; convective clouds = 1 for named thunder/hurricane. These conversions are clearly **NorthStar adapter assumptions**, NOT exact Rockstar runtime semantics. Actual wind heading/gust-event patterns, water ripple strength/duration and wetness profiles are retained in JSON but are not yet fully fed into physics/render subsystems. No original shaders or original rain VFX textures were moved.

## Audio status

- `audio.rpf` (28.54 GB) successfully indexed through SixNG: 7,160 audio banks; index is `Tools/third_party/SixNG/work/index/audio_audio.json.gz` (approximately 29.7 MB). The majority of stream names are hash identifiers, so no entry has been verified as a real rain, thunder, storm or wind recording.
- Absolutely no clip is currently claimed as genuine natural weather sound, extracted or packed to NAC. Distinguish game-produced assets from recordings captured in nature.

## QA and blockers

Completed:
1. SixNG CLI build, RPF9 archive header inspection, indexing, 208 common XML exports without errors.
2. Import script exported 25 original weather profiles; JSON parsed and values spot checked.
3. `node --check` passed for both Sky facade files and `WindFoliageLab/assets/scripts/main.js`.
4. The edited `window_script_bindings_render.cpp` translation unit was compiled successfully using Ninja's exact C++ command independently of failed CMake regeneration.
5. `tests/sky_weather_profiles_smoke.cpp` built and ran: `PASS NorthStar Sky Weather: profiles, rain/snow, transitions, lightning, wind, pause, project`; verifies external registry and stored values.

Open:
- Complete Player build currently blocked by a Ninja regeneration lock (`failed recompaction: Permission denied` on build.ninja). Do not claim the new local API executes in a game until Player has been rebuilt and an on-screen weather QA run has passed.
- Physical rain-drop contacts / puddles were developed in a separate pipeline and **not proven fixed by imported weather profiles**. Need actual GPU screenshots with collision/ripple effects.
- Original GTA VI rain textures, shaders, audio field recordings and linked W_RAIN/W_HURRICANE timecycle files are not decoded or integrated as of this audit.

## Legal/engineering boundary

All proprietary game-derived files remain local under the user's machine and are excluded from publishing. NorthStar's new import code is a source-independent, original implementation. No Rockstar executable was patched or decrypted.
