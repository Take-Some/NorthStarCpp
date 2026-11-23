# Endorphin: velocity-driven directional locomotion (2026-11-22)

## Runtime contract

- **Jolt Physics** owns world translation, collision response, grounded
  deceleration, airborne momentum and the physical stop-before-turn gate.
  YCD tracks are **in-place**; no loop should teleport the Pawn transform.
- **Endorphin** samples the Pawn's measured horizontal velocity and exposes:
  `speed`, `travelHeading`, a separately smoothed presentation `heading`,
  `gait`, `phase` and the physically calibrated animation playback rate.
  `travelHeading` must not be smoothed again when choosing the yaw magnitude
  for a turn clip: otherwise one real 90-degree turn becomes two 45-degree pivots.
- **LocomotionDirectionSelector** is a project-neutral 8-direction selector with
  hysteresis (0, left/right 45, left/right 90, backwards 180), used by
  PlayerCharacterVisual for directional YCD. Missing clips fall back to the
  ordinary gait. The selector changes **animation only**, never Jolt velocity.
- **PlayerCharacterVisual** faces measured travel during free locomotion.
  During equipped first-person ADS it faces the camera target instead; the
  hips/legs choose the corresponding directional gait and the upper-body
  weapon IK remains separate. Turn animations own body yaw only while their
  authored footwork is playing.
- The native skeletal renderer crossfades the outgoing and incoming pre-IK
  poses and phase-matches compatible YCD loops. The grounded foot controller
  applies heel/toe support constraints and clips' `.contacts.xml` markers.

## Measured clip-direction mapping

The original `mm-explore.ycd` suffixes `45l/90l` move feet toward +X in
the imported skeleton's local convention; `45r/90r` move toward -X.
The NorthStar controls use +X for right and -X for left. Consequently, map
**gameplay roles by planted-foot motion, not source-file suffix**.
The eight mappings are verified against decoded YMT/YCD trajectories by
`tests/abby_directional_clip_alignment_smoke.py`.

| Game role | Source clip suffix | Measured travel angle |
| --- | --- | --- |
| walk_diagonal_left | walk-loop-fw-45r | -44.8° |
| walk_diagonal_right | walk-loop-fw-45l | +45.1° |
| run_diagonal_left | run-loop-fw-45r | -44.9° |
| run_diagonal_right | run-loop-fw-45l | +45.1° |
| walk_strafe_left | walk-loop-fw-90r | -89.6° |
| walk_strafe_right | walk-loop-fw-90l | +90.4° |
| run_strafe_left | run-loop-fw-90r | -90.2° |
| run_strafe_right | run-loop-fw-90l | +89.9° |

The measurements are inferred from in-place planted-foot trajectories, **not**
a benchmark of the original game's proprietary movement controller.

## Foot contacts

`characters/abby/animations/mm-explore.ycd.contacts.xml` contains
25 calibrated genuine YCD references and 254 ordered frame-bounded plant/lift
markers, including existing turn clips, forward loops, diagonals and selected
strafe loops. Markers were derived using the imported heel/toe bones and
candidate motor velocities via `tools/analysis/audit_abby_gait_contacts.py`.
Keep Jolt heel/toe probes authoritative; a marker without actual support is
not sufficient proof of ground contact.

**Known gap:** the source `run-loop-fw-90r` did not yield reliable repetitive
planted-foot windows with this offline classifier. Rather than invent
unsupported foot contacts, its explicit marker list remains absent and the
native grounded-foot fallback applies.

## Reproduction

All commands execute from the NorthStarCpp repository root:

```powershell
node tests/locomotion_direction_selector_smoke.cjs
python tests/abby_directional_clip_alignment_smoke.py
python tests/abby_foot_contact_timeline_smoke.py
node tests/endorphin_reaction_motion_smoke.cjs
node tests/weapon_ads_visual_controller_smoke.js
node tests/abby_pistol_demo_smoke.cjs
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
cmake --build out/build --target northstarcpp_player --parallel 4
python tests/abby_direction_change_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_motion_turn_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_aim_strafe_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_sprint_foot_contact_runtime_acceptance.py out/build/northstarcpp_player.exe
```

The ADS integration test must verify both 45-degree and 90-degree cycles
with an equipped weapon and an active first-person ADS state; it also imposes
an upper bound on the 95th-percentile planted-foot displacement.
The native physics reversal test verifies an actual zero-velocity stop before
opposite acceleration, not just a rotation of the skinned model.

## Production acceptance still outstanding

- Repeat visual A/B review at identical camera angles and sample times in
  real gameplay, including weapon reload, abrupt neutral-stop and analog
  steering. These automated tests are **not** a substitute for subjective
  biomechanical acceptance or original-game frame parity.
- Expose **support-relative**, provider-neutral horizontal motion to
  Endorphin for moving platforms; the public `Player.motionState` currently
  reports world-space velocity, which can overstate gait speed on a moving
  carrier.
- Calibrate 90-degree run-left and backward run foot phases with reliable
  contact data and implement genuine 2D gait blend/stride warping to further
  reduce remaining foot slip. Explicit speed and contact measurements,
  not FPS or test pass counts, must decide acceptance.
