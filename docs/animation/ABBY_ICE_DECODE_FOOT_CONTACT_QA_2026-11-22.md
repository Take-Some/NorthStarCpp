# Abby native ICE reconstruction and grounded sole acceptance — 2026-11-22

## Proven original game data

Read-only source: `C:\Games\The Last of Us Part II Remastered\build\pc\main\sp-common.psarc`.
Previously extracted source clips: **1,729** complete ICE payloads from **22**
`actor97/anim-abby-*.pak` banks; three facial entries were streaming
descriptors, not self-contained payloads.

`tools/dev/stage_abby_original_rawchannels.py` now stages the supported
**original** auxiliary RAWCHANNELS in a private `NEF8/YCD v4` archive at
`out/tlou2_native/abby_original/source_channels_ycd_v4/`.

Source-pass totals after disambiguating same-name original entries by their
actual PAK resource offset:

- 22 source banks; 1,732 original ANIM records encountered.
- **1,647** source-derived, nonplayable YCD v4 clips emitted.
- **12,384** native RAWCHANNELS checked by re-encoding the original half-
  precision/full-precision sample streams and comparing byte-for-byte.
- **856,749** source-frame Q/T/S samples checked.
- 71 clips have no supported extracted raw tracks; 14 records remain
  unsupported or invalid (full details in the output manifest).
- **Zero** recovered full-body ICE skeletal streams independently verified.
  The private YCD v4 archive is *not* equivalent to usable gameplay YCD v3.

Source decoding must **not** invent a channel-hash → YMT bone-index binding.
Do not merge an auxiliary stream onto the character skeleton merely because
its name, frame count or approximate pose resembles an existing YCD track.
Current `mm-explore.ycd` provenance checks 257/259 original clip identities
and frame/fps values, but its bone-key accuracy has not been independently
proved. Original animations are copyrighted; private extracted data is
gitignored and is not distributed as a public asset library.

### Next requirements for true original motion

1. Parse the ICE v6 channel/segment tables, variable-rate compressed
   skeletal transform streams, constant tracks and streaming references.
2. Identify the original skeleton/channel hash mapping from native source
   metadata instead of pose-based guesses.
3. Decode all relevant Q/T/S keys, including scale, without inserting
   artificial tracks or silent fallback to rest pose.
4. Independently re-encode or compare against a trusted decoder, accounting
   for quantization tolerances; validate every frame and joint.
5. Only then cook gameplay YCD v3, tag exact source provenance, retain
   original assets privately, and expand the Abby animation graph.

## Real-contact corrections

- `viewport_foot_contact_timeline.hpp` uses the actual YCD sampler period
  `(frames-1)/sample_rate`, rather than `frames/sample_rate`. A seam
  regression checks immediate contact events at the true wrap time.
- Tested heel/toe-velocity support inference as an A/B experiment.
  It raised observed planted duty to ~0.145 in one real-game run, but
  worsened planted heel p95 to **0.218 m** and toe p95 to **0.241 m**.
  The experiment was **reverted**, not installed as production.
- Experimental gait sidecar from `out/build/endorphin_gait_merged_candidate.xml`
  reduced measured heel/toe p95 to ~**0.033 m**, but planted duty was only
  **0.120**, which is insufficient for natural gait acceptance.
  The sidecar remains private and is NOT installed into sharedAssets.
- Retained a separate toe-roll correction: heuristic Jolt-supported stance
  may articulate its toe joint; explicit authored planted stance still holds
  the foot orientation. This is covered by the grounded-locomotion smoke test.

## Production readiness

The existing Abby sidecar intentionally contains verified-structure but
not fully calibrated authored turns, and does not contain production-certified
locomotion contact phases. Candidate gait markers exist only under `out/build`.
They must not be adopted merely because planted-only p95 is small while
actual planted duty cycle is poor.

Foot acceptance requires a repeated deterministic A/B trace covering:
full-frame left/right heel and toe, actual planted duty, support duty,
near-sole duty, measured planted heel/toe p95 and max, reachable releases,
world-root movement, fps/frame pacing, and visual acceptance. A successful
compile does not establish natural gait. Existing pre-change reference:
heel p95 ~0.19 m, toe p95 ~0.21 m, actual planted duty ~0.12,
not accepted.

### Final QA measurements

`northstarcpp_grounded_locomotion_smoke.exe` using Jolt: **PASS**.
The 128-actor test reported p95 ~0.802 ms.

The V8/Vulkan/Jolt native Player executable
`out/build/northstarcpp_player_ice_foot_qa.exe` successfully traversed
the actual Abby movement route. The two-run quality gate
`tests/abby_stance_quality_multirun.py --repeats 2` reported:

- **NOT_ACCEPTED** by design (exit code 2).
- Median actual planted duty **0.09695** against acceptance >=0.35.
- Median stance-and-near duty **0.11485** against >=0.25.
- Heel p95 median **0.16278 m**; toe p95 median **0.17151 m**;
  acceptance requires each <=0.03 m.
- Median maxima: heel **0.23417 m**, toe **0.26749 m**; required <=0.075 m.
- Report: `out/build/abby_stance_quality_20261122.json`.

The candidate gait sidecar remains **experimental**. These repeat
statistics show that the current runtime still does not achieve
production-level natural foot anchoring; no claim of zero sliding is made.

A full CMake Player build encountered a locked, independently running
`render_d3d12.dll` (Windows Permission denied). No process was terminated
and no live DLL replaced. The isolated Jolt grounded smoke was rebuilt
successfully, and Player was linked as a distinct QA executable using
the same updated viewport/runtime object libraries to test Vulkan.

No commit/push or production `dist` overwrite is part of this task.
