# NorthStarCpp — Vehicle AI / Damage / Occupants
2026-11-18. Reference: user-provided vehicleAi.zip (110 entries).
No third-party engine code copied.

**Historical foundation snapshot (2026-11-18):** physical passenger attachment
and safe egress were subsequently implemented in the additive Jolt ABI.
See `docs/vehicles/VEHICLE_PHYSICAL_OCCUPANTS_2026-11-19.md` for the current status.

## Compared domains

- pathfind, VehicleNodeList, VehicleNavigationHelper: directed roads.
- junctions, roadspeedzone: speed limits and junction decisions.
- VehicleIntelligence, driverpersonality: sensing and driver policy.
- TaskVehicleCruise / TaskVehicleGoToAutomobile: vehicle task FSM.
- VehicleAILodManager: time-sliced traffic AI.
- FlyingVehicleAvoidance: specialised airborne navigation.

## Delivered

- vehicle_traffic_ai.hpp: pure, validated obstacle/headway/comfortable
  braking and steering planner; bound to Jolt waypoint driving with
  authored .nvehicle v4 Traffic profile.
- vehicle_road_graph.hpp + vehicle_road_graph_xml.hpp: directed
  road topology, speed limits, adjacency-based shortest-time Dijkstra,
  nearest nodes, disabled links, .nroads XML v1.
- Vehicle.loadRoadGraph(path), Vehicle.routeTo(index,options):
  project asset routing through existing VehicleService.
- vehicle_damage_runtime.hpp: body, engine, steering and running gear
  integrity; Vehicle.applyImpact, Vehicle.damageState, Vehicle.repair.
  Engine/steering damage limits controls. Kinematic collisions use
  measured kinetic-energy loss.
- vehicle_occupant_pose.hpp: one Jolt 6DOF chassis frame determines
  passenger visual/IK/camera anchor. Seat velocity = v + omega x offset.
  Duplicate occupation rejected; seated NPC move intent suspended.
  Vehicle.seatMotion returns point velocity and world position.

## Still open

- **Physics attachment P0:** render-only seat attachment is NOT the same
  as Jolt-owned physical passenger motion. Underlying passenger collider,
  Jolt collision filtering, exit velocity application and same-snapshot
  interpolation need a new optional physics extension.
- **Traffic P0:** import real Night City lanes; junction signals, turns,
  right of way, lane changes, detour, crowd vehicle avoidance and LOD.
  Traffic obey_signals / allow_overtake are not used yet.
- **Damage P1:** Jolt contact impulse events, part-level damage, tire
  failures and replication.
- **Access P1:** animated approach/entry/exit, door reservation and
  safe egress checks.
- GPU scene driving, 3-km stress, p95/p99 and production acceptance.

## Verification

7/7 vehicle/Jolt focused CTests PASS. Node syntax check PASS.
Modified Player window.cpp compile PASS. Full relink blocked by WinError 5:
out/build/archive/northstar_shared.nsp was in use. No production replace,
commit or push.
