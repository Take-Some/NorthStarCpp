# Abby animation sources and continuity — 2026-11-21

## Original source extraction

Input: `C:\Games\The Last of Us Part II Remastered\build\pc\main\sp-common.psarc`.

- Read-only PSARC/DSAR extraction through `tools/dev/tlou2_psarc_local.py`.
- **22** original `actor97/anim-abby-*.pak` banks recovered.
- **1,729** SHA256-checked original compressed ICE animation payloads
  stored under **private** `out/tlou2_native/abby_original/ice/`.
- **3** entries in `anim-abby-player-facial.pak` are external stream
  descriptors rather than complete local ICE clips. Their names/reasons
  remain in the private `manifest.json`.
- Original bank copies are in `out/tlou2_native/abby_original/paks/`.
  No source archive is changed, no copyrighted game bytes are committed,
  and unplayable ICE is never installed as a gameplay-ready YCD.

Existing playable Abby `mm-explore.ycd` has **259** entries. Identity
auditing against the original extracted `anim-abby-player-mm-explore.pak`
found **257/259** exact name/frame-count/fps matches, **255/259**
also matching the recorded source resource offset. Two distinct
`__native_` dictionary aliases are not directly present as source names.
See `out/tlou2_native/abby_original/mm_explore_source_parity.json`.

**Do not confuse this with bone-key parity.** Full skeletal ICE
decompression, channel/bone mapping and independent per-frame Q/T/S parity
are NOT verified. No new original playable YCD collections were fabricated
from these compressed sources. The four existing `getup_*.ycd` remain
original **NorthStar-authored procedural** animations, not TLOU2 extracts.

## Runtime pose continuity repairs

1. **Direct YCD switching** (`viewport_draw.cpp`,
   `viewport_native_clip_phase.hpp`): when switching among looped
   walk/run/sprint/strafe clips, match keyed left/right upper legs, knees,
   ankles and pelvis against the last pre-IK pose; select the best matching
   destination frame. Phase matching occurs once per clip change, not per
   frame. The outgoing pose is preserved for the duration of the switch.
2. **Direct pose crossfade**: apply `smoothstep` easing over 0.22 seconds
   instead of 0.18-second linear interpolation. Sparse action clips keep
   the last pre-IK animation pose for missing bones; never flash YMT bind.
3. **Animation Graph Blend1D**: preserve a continuous integrated
   normalized gait cycle. Its period is interpolated from both sources,
   rather than switching the denominator at 50% blend weight. Notify
   crossings (e.g. footsteps) now use the same integrated phase.
4. **Sparse Blend1D bone masks**: do not blend keyed shoulders/spine into
   bind/T-pose just because another input omits those channels. Preserve
   the last authored local pose when introducing sparse tracks.

## Verification

Commands:

```powershell
python tools/dev/extract_abby_original_native_anims.py
python tools/dev/audit_abby_ice_source_parity.py
cmake --build out/build --target northstarcpp_animation_graph_smoke northstarcpp_player -j 4
out/build/northstarcpp_animation_graph_smoke.exe
python tests/abby_gait_phase_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_motion_turn_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_real_motion_foot_slip_acceptance.py out/build/northstarcpp_player.exe
python tests/endorphin_player_lifecycle_acceptance.py out/build/northstarcpp_player.exe
```

Direct gameplay runtime acceptance: **PASS**, four phase matches over five
requested gait clips; target start seconds **0.1000, 0.8333, 1.1333, 3.2667**.
No `[PERF] ycd ... >100 ms` diagnostics in this run. This is not a
statistical full-frame-time benchmark.

The actual moving-foot QA still measures planted heel p95 slip around
**0.192 m** and toe p95 around **0.211 m**, with only **0.116** planted
duty cycle for its tested route. The remaining foot-contact calibration
is therefore **NOT ACCEPTED** for full natural-motion/zero-slip quality.

## Remaining work

- Fully decode original ICE skeleton channels (not merely auxiliary raw
  channels), verify mapping to Abby's 1,033-joint YMT, and independently
  compare all Q/T/S frames before installing gameplay-ready YCD banks.
- Extend original animation coverage beyond `mm-explore` and create
  semantic locomotion/combat/interaction states with explicit origin.
- Author precise foot-plant/release metadata for original locomotion
  cycles, and validate heel/toe collision points and real supported
  foot duty cycle under Jolt movement.
- A/B GPU review of transitions on multiple surfaces, aiming and
  weapon actions, and actual World Origin Rebase during recovery.
