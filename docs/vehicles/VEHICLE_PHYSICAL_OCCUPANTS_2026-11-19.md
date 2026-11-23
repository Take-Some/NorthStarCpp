# NorthStarCpp Vehicle Physical Occupants — 2026-11-19

Reference: vehicleAi(1).zip (110 entries). SHA256 equals vehicleAi.zip:
1d0a47029acfdb94e18225b730b08aeed47cbaa6d337b4d84534415bc52162f1.
Reference is an architectural study; no third-party code copied.

## Additive Physics ABI
physics_vehicle_occupants_plugin.h defines optional
NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_MODULE_ABI = 0x50484F01,
with attach(vehicle,pawn,seatLocal,seatYaw),
exit(pawn,worldEgress,outInheritedVelocity), and attached(pawn).
Legacy Physics ABI 4 / Vehicle ABI 1 are unchanged.

The Jolt World owns physical mounted passenger state.
A seated dynamic Pawn is removed from broadphase to prevent collision
with its own vehicle and independent gravity/motor simulation.
At every fixed 120Hz Jolt step, its BodyID follows the carrier's actual
6DOF transform. A physically seated Pawn can no longer chase its seat
with an independent physics motor.

The host exposes PhysicsScene::attach_vehicle_occupant,
::exit_vehicle_occupant, ::vehicle_occupant_attached, and supports_*.
Script-facing Vehicle.occupy now attaches Jolt physical passengers;
Vehicle.release rejects still-physically-attached occupants.
Vehicle.exitSeat(index,seat,stableId,{x,y,z}) performs explicit
world-space egress validation, restores the physical body and inherits
v_car + omega x (exitPoint - chassisCenter). Vehicle.seatMotion remains
the common visual/IK/camera seat transform source.
Vehicle destruction with attached passengers is refused. Reconfiguration
while occupied is refused. Hot-reload removal is transactional.

Camera integration: seated first-person camera position now uses the
exact current physics seat anchor directly, bypassing independent
follow-spring translation in the cockpit. Vehicle seat yaw is passed as
camera heading and seat point velocity as CameraTarget velocity. This
does not replace the future shared previous/current render interpolation.

## Verification
- Jolt + Player DLL/EXE build: PASS.
- Vehicle/Jolt focused CTests: 7/7 PASS.
- Integration test: 360 additional Jolt physics samples with variable
  1/30s and 1/120s frame deltas, car steering and independent Pawn input.
  Maximum reported seat drift: 0.000000m (display precision 1e-6m).
- Occupied-vehicle destroy rejection: PASS.
- Obstructed egress rejection, attachment preservation and successful
  safe exit followed by vehicle destruction: PASS.

## Remaining
- Actual Night City 3-km ride, high-speed vehicles, multiple occupants,
  GPU motion interpolation and 1000+frame vibration/performance acceptance.
- Collision-free exit must use full Pawn capsule and moving-sector clearance,
  not only the current conservative sphere approximation.
- Animated door-reservation/boarding FSM, Jolt impact impulse telemetry,
  tire/part damage, replication, road graph import and junction signals.
- No production dist replacement, Git commit or push.
