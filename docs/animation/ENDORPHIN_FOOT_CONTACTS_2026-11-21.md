# Endorphin: Native YCD Foot Contacts / Grounded IK (2026-11-21)

## Delivered
- Both direct `Scene.playAnimation(YCD)` and Animation Graph now deliver `plant/lift` events after creation of GroundedLocomotionController and before its IK solve.
- New VFS sidecar `*.ycd.contacts.xml` indexed by YCD clip name and exact imported frame, validated/cached on cold load. Events survive skipped frames and loop wrap. Invalid optional metadata raises a warning, not a game crash.
- Abby: 14 genuine turn clips and 84 initial frame markers (`mm-explore.ycd.contacts.xml`). These are approximate contact timings, not certified foot strike positions.
- Where the rig uniquely defines left/right upper leg, knee, ankle and toe and the project has no custom IK, initialize two Jolt-grounded leg IK chains automatically. Explicit project configuration takes priority.
- Auto-created IK chains now use 12-ms blend-in, rather than generic 100-ms smoothing, for prompt foot capture.
- `GroundedFootReport` now separates pre-IK target distance and post-IK anchor residual (in meters). Set `NORTHSTARCPP_ENDORPHIN_FOOT_QA=1` for per-foot diagnostics.
- Universal 0.35-m foot reach guard applies to static ground **and moving support bodies**, invalidating unreachable anchors. No phantom replant while the same authored stance phase remains active: explicit lift then plant is required.
- Existing Jolt async heel/toe probes and real physical contact remain the authority, not the authored sidecar.

## Reproduction
```powershell
python tests/abby_foot_contact_timeline_smoke.py
python tools/analysis/calibrate_endorphin_foot_contacts.py --output out/build/endorphin_contacts_candidate.xml
$env:NORTHSTARCPP_PHYSICS_PROVIDER="jolt"
.\out\build\northstarcpp_grounded_locomotion_smoke.exe
python tests/abby_motion_turn_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_real_motion_foot_slip_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_turn_runtime_acceptance.py out/build/northstarcpp_player.exe
python tests/abby_pistol_demo_runtime_smoke.py out/build/northstarcpp_player.exe
```

## Actual native Vulkan + Jolt acceptance
All are per-planted-foot residuals **after** the native leg solver. Numbers vary slightly by frame scheduling.

| Scenario | Baseline mean | Final mean | Baseline p95 | Final p95 |
|---|---:|---:|---:|---:|
| Stationary Pawn / changing travel intent | 7.48 cm | 0.90 cm | 22.97 cm | 2.77 cm |
| Real `Player.move()` Jolt motion | 30.76 cm | 2.40 cm | 110.51 cm | 11.81 cm |

Real Pawn run: +9.15 m X, -10.52 m Z, two turn clip requests, eight unreachable support releases, final 58 planted samples, 16.86 cm maximum after-IK anchor residual. Synthetic turn run: two clips, 180-degree facing, 35 planted samples, 8.01 cm maximum.

**Limits**: Reducing residual by releasing physically unreachable contacts also reduces the count of planted samples; it does not prove zero visible foot sliding. These numbers measure ankle-versus-anchor error on planted frames, not all-frame heel/toe contact. The shipped contact markers are initial estimates; the offline `tools/analysis/calibrate_endorphin_foot_contacts.py` derives candidates from actual YMT/YCD ankle transforms but never overwrites authored assets automatically.

## Balance, ragdoll and recovery — remaining
A complete rigid-body ragdoll system does **not** exist in the current NorthStarCpp implementation. Endorphin has event-driven obstacle/landing/stumble reaction selection but not a true per-bone physical recovery solver. Remaining work: Jolt bone bodies and anatomical joints, animated-to-physical motor blending, support polygon / center-of-mass balance control, get-up direction and pose choice, grounded clearance, seamless physics-to-animation attachment, runtime validation on irregular ground and platforms.

No repository-wide resets, commits, pushes or `dist` replacement performed.
