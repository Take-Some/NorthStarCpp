# Native BlendSpace2D, stride warping and moving-support locomotion
**Status: implemented / integration in validation; strict Abby foot-contact acceptance is NOT met.**
**Date:** 2026-11-22.

## Architecture and ownership

**Physics:** Jolt remains authoritative for position, speed, contact, braking,
support movement and airborne momentum. In-place YCD animation can neither
start reversing the capsule nor teleport it.

**Moving bases:** the optional ABI
`physics_support_motion_plugin.h` exposes Jolt's support velocity in world X/Z.
`PhysicsScene::player_support_velocity()` is zero for providers without this
capability. `Player.motionState()` keeps existing world-space `velocity` and
`horizontalSpeed`, and additionally exposes `supportVelocity`,
`relativeVelocity` and `relativeHorizontalSpeed`. Endorphin uses the
relative value while grounded, but world velocity while airborne. The
stand-on-a-5m/s-platform -> idle and walk-relative-to-platform -> walk cases
are checked in `tests/endorphin_support_relative_smoke.cjs`.

**Native BlendSpace2D:** an `AnimationGraph` state may contain
`<Blend2D x="localX" y="localZ"><Point x="…" y="…" ref="…"/>…</Blend2D>`.
This is a true skeletal-pose blend, not a single selected YCD. The 2D sampler
finds the smallest triangle that contains the requested velocity, performs
barycentric interpolation, and projects samples outside the convex hull
onto the nearest edge. Only keyed bone transforms participate. Compatible
YCDs are sampled at the graph's common step phase. A dominant source owns
plant/lift notifications to avoid contradictory events from overlapping
clips. The calculation is provider-independent C++.

**Stride warp:** `AnimationGraphInstance::stride_warp()` estimates the
requested-to-weighted-authored speed ratio, bounded to [0.75,1.25]. The
GroundedLocomotionController applies a capped horizontal correction only to
a nonplanted swing-foot IK target (approximately -5 to +6.5 cm). Planted
heels and toes stay locked to Jolt support points; the capsule does not
inherit any animation transform.

## Public interfaces

```javascript
// After startup, on a real skinned actor with a compatible rig.
Scene.setAnimationGraph(entityIndex,
    "characters/abby/animations/locomotion_2d.nagraph.xml");

// Each gameplay update. These are LOCAL (body-relative) m/s.
Scene.setAnimationGraphParameter(entityIndex, "localX", localSpeedX);
Scene.setAnimationGraphParameter(entityIndex, "localZ", localSpeedZ);

// Return to authored one-shot or state YCD playback.
Scene.setAnimationGraph(entityIndex, "");
```

To enable opt-in through a character XML profile, specify the optional
`locomotionGraph="characters/<resourceOwner>/animations/<name>.nagraph.xml"`
attribute in its `<Resources .../>`. PlayerCharacterVisual will submit
body-relative velocity to the graph while in grounded locomotion, and
release the graph for authored turns, jumps, reloads and reactions.

**Do not enable this for the active production avatar yet.** The supported
asset graph and its original YCDs must match the actor's skeleton.

## Authored asset and foot-contact calibration

The 14-node template is
`characters/abby/animations/locomotion_2d.nagraph.xml`.
A matching copy under `characters/tmp/abby/animations` supports the
concurrently relocated original Abby resources. The script
`tools/analysis/calibrate_abby_blendspace_contacts.py` derived 170
notify markers from real YCD frame counts and the existing heel/toe sidecar.

The following samples intentionally have no automatically fabricated gait
contacts because the calibrator could not establish reliable repeatable
stance windows: run-loop-fw-90r, run-loop-bkwd-180 and idle. Native Jolt
support probes remain active.

The engine supplies the optional graph API but does **not** force this graph
into the active character. Current asset changes are being performed by
other workflows, including migration to `female_urban_01`. No production
character file was overwritten to turn on BlendSpace.

## Validation and A/B findings

Passing checks:
- Native `animation_graph_smoke` (Blend1D, Blend2D, barycentric weights,
  synchronized clips, malformed graph rejection, notifications, YCD loading).
- `scene_blendspace_api_smoke.cjs`: public validated X/Z graph API.
- `weapon_ads_visual_controller_smoke.js`: opted-in presentation graph
  forwards X/Z velocity and preserves ADS lifecycle.
- `endorphin_support_relative_smoke.cjs`: idle on moving base and
  support-relative walking, airborne world momentum.
- Actual V8/Vulkan/Jolt direction reversal regression (3 stops).

Rig-isolated A/B test:
`tests/abby_blendspace_runtime_acceptance.py` stages a temporary copy of
the demo, rebinds the original Abby YDD/YMT/YCD in the **temporary project
only**, creates a temporary NSCK scene with Grounded Foot IK, and executes
the same fixed-camera Player.move trajectory with and without the graph.
The staging tool reads Abby's heel/ball/toe transforms from its YMT, avoiding
identical fabricated right/left offsets.

Observed results vary with frame scheduling. Measured examples include
baseline p95 sole slip near 0.20 m and graph p95 sole slip ranging roughly
0.07–0.24 m by foot, with only about 4–7% physically planted samples
in some graph runs versus around 21% in baseline runs. This is **not a
production-quality pass** despite the graph being functional.

Acceptance targets (explicitly chosen engineering targets, not established
biomechanical reference values):
- p95 of both planted heel/toe slip <= 0.10 m,
- actual physically planted duty >= 0.15,
- no unintended foot teleport, twist, action interruption or frame spike,
- identical camera/input A/B playback plus manual frame review.

Run a strict diagnostic:
```powershell
$env:NORTHSTARCPP_QA_STRICT="1"
python tests/abby_blendspace_runtime_acceptance.py out/build/northstarcpp_player.exe
```
The strict gate is currently expected to fail; ordinary QA only establishes
that the BlendSpace, YCD sampling, IK and Jolt pipeline execute.

## Blocking build state

The animation C++ library and `northstarcpp_animation_graph_smoke.exe`
have been built and the native graph test passed. The latest full Player
rebuild is currently blocked by the **independent asset cooking validation**:
`YMAT member identity changed: characters/humanoid/variants/female_urban_01/materials/urban.ymat; migrate explicitly`.
Do not reset or overwrite this material or bypass asset identity checks.
The last successfully built Player remains available, but it must not be
claimed to incorporate subsequent unlinked changes.

A **manual visual** head-to-head acceptance on matching camera tracks
has not been performed. Automated trajectory and foot telemetry are useful
but do not establish convincing weight transfer, contact or pose quality.

## Next technical work

Priority: source-contact-phase alignment across the 14 clips, robust foot
landmark synchronization, stable support lock across blend triangles,
source-specific heel/toe rig calibration under a common body frame and
repeatable GPU frame captures. Promote the graph to character defaults only
after the A/B quality gates pass.
