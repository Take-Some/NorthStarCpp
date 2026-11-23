# Endорфин — Player lifecycle (2026-11-21)

## Status

**Physically simulated ragdoll entry and skeletal rendering are integrated
and accepted in a live Player with V8 + Vulkan + Jolt.**
**Get-up animation and live motor reattachment remain unaccepted.**

## Runtime

- `Physics.startRagdoll(pawnId)` explicitly requests ragdoll control.
  `Physics.ragdollState(pawnId)` reports `requested`, `active`,
  and `getupRequested`; `Physics.getUpRagdoll(pawnId)` requests recovery.
  Native scene IDs may be safe-integer digit strings or numbers.
- The authoritative physical actor is the Player Pawn; its skinned
  `SkeletalMesh` is a separate child. Viewport resolves the owner ID
  and uses `PhysicsScene::controlled_index()` for motor transfer.
- Viewport evaluates the current imported YCD pose, maps validated
  `root/spine/shoulders/elbows/head/pelvis/legs` to 16 Jolt capsule
  bodies, then transfers collision response to ragdoll with native
  `NorthStarPhysicsRagdollMotorApi`. The old Pawn stays addressable
  but becomes a sensor with gravity disabled and zero velocity.
- When active, the skinned mesh samples actual Jolt body positions and
  rotations every frame through `RagdollPoseBridge`. Animation root
  motion, authored foot IK, camera look-at and ADS grip IK do not override
  the physically simulated pose. The JavaScript visual controller also
  suspends gait and turn-clip updates during ragdoll.
- Native `restore_ragdoll_motor` checks the full authored Pawn collision
  shape against world geometry and checks a supporting ground normal
  before reactivating the motor. It fails closed if the volume is blocked.
  This *native API* has been tested but cannot be invoked as completed
  gameplay get-up until matching get-up animation exists.

## QA

`cmake --build out/build --target northstarcpp_player
northstarcpp_endorphin_ragdoll_smoke -j 4`

`python tests/endorphin_player_lifecycle_acceptance.py
out/build/northstarcpp_player.exe`

Real scripted AbbyPistolDemo, Vulkan/Jolt/V8:
- **PASS** JS start request and 112 active physical-ragdoll frames;
- **PASS** per-frame physics-to-skeleton pose in Viewport;
- old Pawn after-handoff horizontal drift = **0.0000m** in the
  stricter frame-by-frame test. Request-to-final displacement was
  approximately **0.02m**, including the handoff frame.
- Jolt motor handoff now switches the old Pawn to a kinematic sensor,
  not merely a dynamic sensor; otherwise persistent contacts caused
  several centimetres of drift in the initial implementation.
- **PASS** get-up request remains pending instead of forcing unverified
  stand-up; no dual motor/physics ownership.

Native `endorphin_ragdoll_smoke`:
- **PASS** 3-part and 14-part linked Jolt bodies;
- **PASS** gravity, impulses, cleanup and duplicate actor validation;
- **PASS** animated skeleton receives physically displaced joint poses;
- **PASS** physics Pawn sensor handoff, movement-input rejection,
  collision-blocked motor recovery, successful clear-space recovery.

Regressions on new Player:
- `abby_turn_runtime_acceptance.py` — PASS, 90 degree turn;
- `abby_motion_turn_runtime_acceptance.py` — PASS, two locomotion
  turns, final 180 degrees;
- `abby_pistol_demo_runtime_smoke.py` — PASS on Vulkan/Jolt/V8.

## Outstanding acceptance

The available Abby `*.ycd` dictionaries have no validated
front/back/side prone-to-standing animations. `getUpRagdoll()`
therefore **does not yet complete recovery**. Requires authored or
properly retargeted clips, physical support and orientation/settling
classification, synchronized get-up animation, and reattachment at the
correct grounded animation frame without visual teleportation.
Also needed: ragdoll collision reactions driven automatically by
physical impacts, player camera following dynamic ragdoll, persistence
across streaming and world origin rebase, multiple-rig support and
visual GPU capture/QA for all body positions.

The controlled entry is opt-in, not automatic on a fall or collision.
The existing physics provider ABI remains unchanged; new optional
ragdoll and motor extensions are additive. Production `dist` not
replaced; no git commit/push.
