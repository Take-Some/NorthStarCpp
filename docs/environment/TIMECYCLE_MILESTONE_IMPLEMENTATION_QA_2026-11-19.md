# NorthStarCpp — TimeCycle production milestone implementation and QA
Date: 2026-11-19. Status: **PARTIAL ACCEPTANCE / RELEASE BLOCKED**.

This report supersedes historical benchmark status in
`TIMECYCLE_PRODUCTION_QA_2026-11-19.md` where a pre-weather D3D12 run passed.
No commit/push, version bump or release/dist replacement was performed.
The working tree contains unrelated user changes, which were preserved.

## 1. GPU Vulkan/D3D12 sky color

**Root-cause fix:** `modules/render/vulkan/material_spirv.hpp`, in
`NS_GPU_SKY && NS_GBUFFER`, previously wrote the sky radiance into both
the albedo and the emissive MRT. `deferred_resolve.frag` adds both for
unlit pixels. The Vulkan sky is now emitted in *emissive only*.
No brightness fudge factor or backend-specific exposure multiplier was added.

Vulkan and D3D12 GPU smoke: both PASS `--gpu-uniforms --volume-sweep --save-sky`.
Each captured 23 real GPU frames, including weather volume outside/border/inside.

| Scene | D3D12/Vulkan mean luminance before | After |
|---|---:|---:|
| Noon | 0.562 | 1.121 |
| Sunset | 0.540 | 1.080 |
| Weather outside | 0.549 | 1.098 |
| Weather boundary | 0.565 | 1.129 |
| Weather inside | 0.587 | 1.173 |

**Residual parity blocker:** 8–17% luminance mismatch, cloud pixel differences.
Detailed paired 8-bit image statistics:
`out/qa/timecycle_nightcity/gpu_visual_parity.json`.
Color-managed HDR/SDR exposure validation has not passed.

## 2. Native Qt TimeCycle editor

`modules/editor/qt_sky_timecycle_editor.hpp` has native GPU-time callback
and a QWidget-based timeline. Regression uncovered and fixed two
Windows Qt lifetime defects:
- stack children were constructed before owning tab widgets; tab destruction
  double-deleted their children, producing heap corruption;
- the original XML QFile stayed open, preventing QSaveFile atomic replacement.

`northstarcpp_sky_timecycle_qt_timeline_smoke` executes an offscreen Qt
event loop, moves the slider, validates GPU-preview callback values,
cancels without mutating XML, saves edited values, and reparses XML
including precipitation fields. **PASS** with regular CMake target.

This is a Qt UI/callback test, **not** evidence of correct GPU pixels while
scrubbing inside the running Qt Editor window. Human visual acceptance pending.

## 3. KaylaNightCity Highway 101 authored traversal

Scene: `Projects/KaylaNightCity/main.nscn` (107 actual NEF8 objects).
One XML TimeCycle profile:
`Projects/KaylaNightCity/assets/timecycles/highway101_prologue.xml`,
linked by `main.nscn.sky.json`.

The northern weather volume is explicitly marked as `rain` with
`precipitationIntensity="0.65"`, strength 1.0; the southern weather zone
contains fog/haze and no precipitation.

`northstarcpp_sky_nightcity_traversal_smoke`:
- actual VFS profile and scene parse;
- 600 steps, scene-space observer X=845,Y=31,Z=2330→2130;
- rain entry/exit transitions: 2; peak precipitation 0.648;
- `EngineVfxSystem` weather particles: 135 peak concurrent;
- global world time invariant at 12:00;
- outputs `out/qa/timecycle_nightcity/highway101_traversal.csv`.
**PASS**. This is a physically relevant *observer* path, but not a
controller-driven Jolt pawn gameplay walkthrough.
No unverified Watson/City Center volume polygons were invented.

## 4. Precipitation VFX and original weather audio

Changes:
- `sky_environment_volumes.hpp`: priority-blended weather types
  `None/Rain/Snow`, validated intensities, no rain inferred from haze.
- `sky_timecycle_profile.hpp` / `qt_sky_timecycle_editor.hpp`: author/read
  `precipitation` and `precipitationIntensity` in the project's XML.
- `window_runtime_frame_loop.inc`: feed authored rain/snow through the
  **existing** `FpsWeaponEffects::world_vfx()` (particle kinds 7/8).
  Shelter/interior/underwater influence attenuates precipitation.
- Historical as of 2026-11-19: the engine used synthetic 2-s PCM loops for
  rain and wind. That implementation was **deleted on 2026-11-23**; current
  weather audio is recorded NAC playback via `api/sky/weather_audio.js`.

Audio DSP:
- `audio_environment_plugin.h`: optional ABI v3, existing ABI1/2 unchanged.
- Native Mixer has per-sample underwater 850-Hz low-pass and reduced stereo
  width, with smooth restoration on surfacing.
- `AudioEngine::supports_environment_filter()` and `set_underwater()`
  query optional provider extension, validated in module_contracts.
- The provider `audio_northstar.dll` exposes new optional descriptor.

`northstarcpp_audio_environment_mixer_smoke` **PASS**:
6 kHz PCM energy: dry 32,000,824; submerged 663,819.5;
recovered 32,000,898. Historical rain/snow synthetic loop checks have been
removed from the current regression; underwater DSP checks remain.

Not yet accepted: live speaker capture, physical wet decals, rain collision
splashes, underwater reverb and true refractive GPU water distortion.
The current underwater GPU look is a Filmic grade, not full water optics.

## 5. Current post-change performance, whole Night City gameplay

Vulkan updated build: 1000 frames / 999 GPU timestamp samples, **PASS**.

| Vulkan measure | p95 (ms) | p99 (ms) |
|---|---:|---:|
| CPU frame wall | 41.692 | 46.189 |
| GPU frame | 12.946 | 13.702 |
| CPU rendering | 38.252 | 43.276 |
| Frame interval | 41.796 | 47.353 |

D3D12 post-change 1000-frame benchmark **BLOCKED**: intermittent access
violation `0xC0000005` before final report. A previous successful
1000-frame report was preserved under `*.pre_weather`, and cannot certify
the current build.

GDB stopped at `boost::property_tree::json_parser::read_json_internal`,
from `runtime_script_contracts::script_args()` called through an
`engine.input` ScriptRuntime host callback. Stack does **not**
establish whether input JSON is corrupt or another subsystem overwrote
memory; root cause remains unconfirmed.

## 6. Automated tests, reports and release gate

Run:
```powershell
cmake --build out/build --target northstarcpp_player northstarcpp_editor_qt northstarcpp_render_vulkan northstarcpp_audio_northstar northstarcpp_sky_timecycle_qt_timeline_smoke northstarcpp_sky_nightcity_traversal_smoke northstarcpp_audio_environment_mixer_smoke -j 2
python tools/qa/run_timecycle_milestone_smokes.py
python tools/qa/compare_timecycle_gpu_frames.py
python tools/qa/timecycle_production_gate.py
```

`run_timecycle_milestone_smokes.py` runs seven **actual executable**
tests and writes `out/qa/timecycle_nightcity/milestone_smoke_results.json`.
Latest run: **7 PASS / 0 FAIL**.

`timecycle_production_gate.py` writes
`out/qa/timecycle_nightcity/production_gate.json` and intentionally
returns exit 3 while any required shipping criteria remain unverified.

## Remaining P0 production blockers

1. Diagnose/fix D3D12 intermittent `script_args`/input path AV with
   lifetime instrumentation and repeat complete multi-run 1000-frame QA.
2. Match remaining Vulkan/D3D12 sky color and 3D cloud rendering with
   color-managed HDR/SDR reference captures, not only mean luminance.
3. GPU pixel capture of Qt live timeline scrubbing (and save/cancel).
4. Physical Jolt player driving through authored precipitation with
   rain audio output capture, gameplay re-entry, teleport and scene reload.
5. Separate VFX rain collisions/wet surfaces, underwater reverb and water
   refraction/distorion GPU pass; then evaluate audio/image parity.

Functional smoke tests are not a release certificate.
