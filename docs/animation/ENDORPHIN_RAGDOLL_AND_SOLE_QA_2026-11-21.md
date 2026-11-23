# Endorphin — Native Ragdoll and Foot-Sole QA (2026-11-21)

## Implemented

An optional Jolt `NorthStarPhysicsRagdollApi` (ABI 0x50524701) creates,
simulates and destroys actor-owned capsule rigid bodies connected by
SwingTwist joints. The provider supports gravity, impulse application,
pose readback and safe cleanup; host methods are exposed through
`PhysicsScene`. `endorphin_ragdoll_bridge.hpp` converts an animated
`SkeletonPose` into initial Jolt body transforms and maps simulated
positions/orientations back onto a separate skeletal pose.

`endorphin_recovery.hpp` implements a staged policy
Animated -> Ragdoll -> Settling -> AwaitingGetUp -> PlayingGetUp ->
Animated, requiring actual stable ground contact, an authored get-up
clip, clearance and motor reattachment acknowledgements.

Native `endorphin_ragdoll_smoke.cpp` validates 3-body and 14-body
chains, gravity, impulses, cleanup, re-creation, recovery policy and
physics-to-skeleton transfer. These are tested core capabilities,
NOT a live gameplay ragdoll.

## Full-frame sole quality

Extended `GroundedFootReport` with heel/toe contact, plant duty,
world-space anchors, moving-platform tracking and actual post-IK
heel/toe residuals. Set `NORTHSTARCPP_ENDORPHIN_FOOT_QA=1`.
`tests/abby_real_motion_foot_slip_acceptance.py` now measures
ALL foot frames, not only planted feet.

Native Player/Jolt/Vulkan tests:
- Production Abby 14-turn metadata: planted duty ~8–13%;
  Jolt ground-hit duty ~59–60%.
- Candidate 14 turns + 9 locomotion clips: planted duty ~12–14%.
- Candidate plus experimental orientation locking: heel/toe p95
  frequently ~8–12cm / 4–8cm, varying between frame-scheduled runs.
- **Zero foot sliding has NOT been achieved.** Low coverage invalidates
  a claim based on low ankle-only residual error.

`tools/analysis/calibrate_endorphin_foot_contacts.py` samples genuine
YMT/YCD heel/toe bone world trajectories, compensating for approximate
Pawn velocity. It outputs per-frame CSV and optional gait-loop sidecar
candidates into `out/build`. Production contact metadata remains
untouched until multi-run and visual acceptance.

## Reproduce

```powershell
$env:NORTHSTARCPP_PHYSICS_PROVIDER="jolt"
.\out\build\northstarcpp_endorphin_ragdoll_smoke.exe
.\out\build\northstarcpp_grounded_locomotion_smoke.exe
python tests/abby_real_motion_foot_slip_acceptance.py out/build/northstarcpp_player_endorphin_orient_qa.exe
python tests/abby_real_motion_foot_slip_acceptance.py out/build/northstarcpp_player_endorphin_orient_qa.exe out/build/endorphin_gait_merged_candidate.xml
```

## Remaining

The ragdoll/pose bridge is NOT connected to actual live Player/Viewport,
collision-safe capsule motor handoff, per-rig get-up clips or balance
control. Required: true scene lifecycle integration, COM/support
polygon, contact-driven stumble, appropriate front/back/side get-up,
real-world collision clearance and animation-to-physics reattachment.
For foot IK: improve real-ground contact duty, measure same-scene
p95/p99 with fixed Jolt trace, verify heel/toe on slopes and platforms.
No commit/push or production `dist` replacement.
