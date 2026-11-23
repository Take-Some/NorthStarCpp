# Player Motor — Stop Before Direction Change
2026-11-22

## Requirement

A grounded Player must STOP before accelerating into an opposite or
perpendicular direction. The old input must not carry the Pawn forward as
the animation starts changing directions. A small stick/camera correction
should not cause a forced stop.

## Implementation

- `engine/northstarcpp/modules/physics/jolt/jolt_direction_change.hpp`:
  bounded, deterministic `StopBeforeTurn` controller, with its own
  `braking_` and `hold_seconds_` state. A requested heading more than
  ~65 degrees away from the present horizontal velocity enters braking.
  Ground speed is reduced by **90 m/s²** in each fixed 120Hz step.
  Once stopped the motor holds relative horizontal velocity at exactly zero
  for **100 ms** before enabling new-direction acceleration.
- `engine/northstarcpp/modules/physics/jolt/jolt.cpp`: the motor runs on
  the Jolt simulation step and applies velocity relative to the current
  support/carrier, not world-space velocity. Vertical Jolt velocity and
  moving-platform speed are preserved. If an old gait animation submits
  root motion opposing the new input, that stale translation is suppressed.
  No transform teleportation occurs. No player velocity cap or new
  per-frame GPU work is introduced.
- The stop controller resets on Pawn possession, suspended ragdoll and
  vehicle occupancy. Airborne control retains previous momentum semantics.
- Grounded input release also brakes rather than preserving old lateral
  motor speed indefinitely. Small analog steering changes are exempt.
- `NORTHSTARCPP_QA_DIRECTION_STOP=1` enables native diagnostics only for
  actual fixed-step zero-velocity events.

## Tests

`tests/jolt_direction_change_smoke.cpp` verifies 180-degree braking,
zero-velocity dwell, 90-degree changes, small stick corrections, grounded
input release, root-motion ownership, airborne momentum and preservation of
support-platform velocity. CMake/CTest target:
`northstarcpp_player_direction_change_smoke`.

`tests/abby_direction_change_runtime_acceptance.py` creates an isolated
AbbyPistolDemo copy and drives the actual V8 + Vulkan + Jolt Player through
forward, reverse, 90-degree strafe and reverse strafe. It checks three
independent fixed-step stop events at **(0,0)** relative velocity and
verifies the character accelerates in the new direction only after a
stopped phase. Running twice avoids relying on a single lucky frame.

Do not treat this as acceptance of full Abby foot-plant quality; foot
sliding and full original compressed skeletal ICE decoding are separate
ongoing workstreams. Existing stable YCD/bone identities are untouched.

No source-game references added to the shipped Abby assets. No
production distribution was overwritten, no commit/push performed.
