# NorthStar Endorphin — locomotion and animation-driven facing (2026-11-21)

## Objective and non-negotiable invariant

Character **world yaw may change only while an authored, accepted turn YCD clip is active**.
Do not set the mesh rotation directly from camera yaw, velocity yaw, control input,
or AI steering. Movement direction is an **intention** that selects the appropriate
footwork transition. The head/neck may track travel or aim independently within
anatomical limits. No unanimated mesh spin is an acceptable fallback.

## Inspiration and boundaries

The local GTA V reference tree was inspected read-only for architectural guidance:
- `game/task/Motion/Locomotion/TaskHumanLocomotion.h`: distinct idle / turn /
  start / move / turn-180 / stop states, movement smoothing, clip transitions.
- `game/task/Motion/Locomotion/TaskMotionStrafing.h`: 360-degree strafe policy,
  clip phase synchronization and separate desired/actual motion directions.
- `game/animation/MovePed.h`: locomotion and upper-body layers, animated /
  ragdoll modes and transition blending.
- `rage/naturalmotion/`: behavioural/physics reference architecture.

NorthStar implements its own state policy in JavaScript; **no GTA/NaturalMotion
source is copied or linked**. This is not an implementation of licensed Euphoria.

## Ownership

1. **Jolt**: collision, authoritative Pawn position/velocity, ground contact,
   landing and impact. Rendering must not telekinetically move the physics body.
2. **Endorphin** (`sharedAssets/api/character/endorphin.js`): movement observation,
   gait hysteresis, desired travel heading, phase/reaction classification,
   landing thresholds; no direct scene rotations.
3. **PlayerCharacterVisual** (`character/player_visual.js`): separate look and
   body orientation, animation selection, clip-driven turns. Stationary turns
   target camera/aim; locomotion turns target travel direction. A native
   turn playback request must be accepted before changing yaw.
4. **CharacterController** (`character/Character.js`): NPC/generic character
   path, animation-driven rotation, project-defined action override support.
5. **AnimationCatalog/Abby XML**: authored `turnDegrees`, `turnBegin`,
   `turnEnd`, `turnFinish` timing; all 14 turn roles validated against NEF8 YCD.
6. **C++ Skeletal/IK**: native pose sampling, bone attachment, two-bone IK and
   `GroundedLocomotionController` heel/toe probes and foot lock reports.
   Grounded contacts are already supported; this change does not claim a new
   foot-lock solver.

## Turn policy

- When standing, select a dedicated `turn_left|right_<angle>` clip and do not
  change actor heading before playback and its foot-stepping interval.
- When moving, prefer `turn_move_*_walk` or `turn_move_*_run` and continue
  in the new facing direction. If no matching transition exists, fallback to
  an authored idle-turn clip; never fallback to free yaw.
- Keep the yaw target at an authored step angle rather than teleporting to
  the instantaneous desired yaw.
- Use the authored timing window and a smooth monotonic interpolation only
  while a valid clip is active; the camera is never a root-angle override.
- While ADS, preserve aim-directed upper body/head behaviour. While walking
  without ADS, look toward travel; update of the torso remains step-gated.
- On airborne/reaction/weapon reload, do not allow an unsynchronized turn.
- Clips that are unavailable or rejected by the native provider cannot
  authorize a synthetic rotation.

## Implemented motion/reactivity

`Endorphin.sample()` returns `phase`:
`idle | starting | moving | stopping | takeoff | airborne | reacting`,
alongside gait, target heading, unit direction and playback rate.

Grounded crouch-idle is represented where authored, and the event policy
recognizes obstacle, trip/stumble, recover and graded landing. The project
must still supply animation assets for each optional reaction; the engine
falls back to existing gait/idle animation rather than inventing one.

## Reproducible acceptance

```powershell
node tests/endorphin_reaction_motion_smoke.cjs
node tests/character_head_look_smoothing_smoke.cjs
node tests/character_turn_animation_only_smoke.cjs
node tests/animation_catalog_smoke.cjs
python tests/abby_turn_timing_smoke.py
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
python tests/abby_motion_turn_runtime_acceptance.py out/build/northstarcpp_player_endorphin_qa.exe
python tests/abby_turn_runtime_acceptance.py out/build/northstarcpp_player_endorphin_qa.exe
python tests/abby_pistol_demo_runtime_smoke.py out/build/northstarcpp_player_endorphin_qa.exe
```

Native test results on V8 + Jolt + Vulkan (2026-11-21):
- Moving transition sequence: two authored transitions and final 180°.
- Idle turn: one native 90° clip request and final yaw ~90°.
- Abby demo startup: PASS with functional Player/Pawn/pistol and SDK bootstrap.

The QA Player executable is linked to a different filename because Windows
refused overwrite of the current `northstarcpp_player.exe`. Do not claim that
the installed `dist` was updated.

## Remaining work

- Foot-contact-aware turn synchronization: authoritative per-clip plant/lift
  markers currently reach the C++ ground solver through animation graphs only;
  direct JS `Scene.playAnimation` does not publish these markers.
- Measure toe/heel anchor slip in a GPU acceptance replay, including slopes,
  moving platforms, acceleration and 180° turns; record max slip in metres.
- Improve start/stop and idle-to-motion blend with transitions authored for
  each rig rather than relying on abrupt clip switches.
- Reconcile the generic CharacterController with the direct-visual controller
  behind one reusable footwork state machine; keep high-frequency IK in C++.
- Validate real player-controlled walking, impacts and ragdoll transitions on
  a visually observed, non-synthetic gameplay session.
