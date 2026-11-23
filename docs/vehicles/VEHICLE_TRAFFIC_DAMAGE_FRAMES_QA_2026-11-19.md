# NorthStarCpp — Vehicle Traffic, Damage, Occupants and Frame QA
**Date:** 2026-11-19
**Status:** focused implementation and regression, not full Night City production acceptance.
**Architecture:** independent `engine.vehicle` domains with optional Physics ABI extensions. No third-party vehicle source was copied.

## Architecture inventory

| Domain | New module | Runtime path | Verified |
| --- | --- | --- | --- |
| Signals/Junctions | `vehicle_junction_control.hpp` | `.nroads` Signal + Link signal; `Vehicle.configureSignal/setSignal/signalState` | Green/yellow/red, yellow dilemma, manual override, unknown signal fails closed |
| Road lanes | `vehicle_road_graph.hpp`, `vehicle_road_graph_xml.hpp` | Directed links, optional lane ID, lane-change direction, authored lane width 2.2..7m | Dijkstra, one-way rejection, XML metadata |
| Lane clearance | `vehicle_lane_safety.hpp`, `window_vehicle_lane_awareness.inc` | Provider-backed lateral/front/rear sweeps and conservative gap/headway | Positive/negative planner tests; full traffic stress open |
| AI LOD | `vehicle_ai_lod.hpp` | Near/full; 15Hz medium; 4Hz remote; 1Hz dormant | Bounded deterministic scheduling tests; emergency braking and Jolt physics never throttled |
| Damage | `physics_contact_impacts_plugin.h` and Jolt contact listener extension | Pre-solve Jolt EstimateCollisionResponse -> bounded events -> VehicleDamage | Falling dynamic body produces estimated impact event; not a final solver impulse |
| Access | `jolt_vehicle_occupants.inc` | Jolt owns passenger collision state; physical seat transform per fixed step | Three-pax steering/variable-delta/exit test |
| Full shape egress | Jolt `CollideShape` | Uses actual authored physical collider, not spherical proxy | Obstructed exit preserved attachment; clear exit restores body |
| Coherent render pose | `physics_vehicle_frame_plugin.h` | Optional `PhysicsScene::native_vehicle_render_pose` from previous/current Jolt COM and quaternion SLERP | Jolt frame API negotiated + multi-occupant ABI test; visual scene test still open |

## `.nroads` XML example

```xml
<NorthStarRoadGraph version="1">
  <Node id="100" x="0" z="0"/>
  <Node id="200" x="0" z="24"/>
  <Node id="300" x="3.5" z="24"/>
  <Signal id="7" green="18" yellow="3" red="16" offset="0"/>
  <Link from="100" to="200" speed_mps="12"
        lane="1" lane_width="3.5" signal="7"/>
  <Link from="200" to="300" speed_mps="8"
        lane="2" lane_change="2" lane_width="3.5"/>
</NorthStarRoadGraph>
```

Each link is directional. `lane_change=1` means left, `2` right, `0` none.
The route controller creates an upstream gate stop for controlled edges.
A vehicle stopped at an intermediate red light does not discard its route.
The planner checks a lateral lane sweep plus forward/rear clearance
before proceeding; it does not teleport/change vehicle physics directly.

**Current traffic limitations:** no active population/occupancy grid,
no dynamic road network sector importer, no fully autonomous overtaking,
no intersection conflict phase arbitration or pedestrian predictions.
Road signal phases are authored; inconsistent authoring can still yield
conflicting greens.

## Same Jolt frame for vehicle, passengers and cockpit

The native Jolt World stores previous and current COM position/rotation on
each fixed 120Hz physics step; the optional VehicleFrame ABI interpolates
translation and quaternion orientation with one `alpha = accumulator/dt`.
The render-only vehicle chassis, wheel/door transforms and seat sockets use
`native_vehicle_render_pose()`. A seated first-person camera takes its
position from the same seat socket; its world yaw follows the carrier with
relative player look input.

Motor controls, braking and collisions remain evaluated from the current
authoritative Jolt pose, **never** the visual interpolated pose. This avoids
a second motion integrator. Direct Pawn collider attachment still uses
the physics-step chassis pose and does not re-enter physics while seated.

The previous/current frame API is optional: older providers transparently
use current vehicle pose.

## Damage source precision

Jolt invokes `OnContactAdded` *before* solving collision constraints.
`EstimateCollisionResponse` yields an approximate normal contact impulse
and available energy; values are labeled `estimated_*` and never advertised
as measured final solver impulses. Contact estimate telemetry is bounded,
thread-safe and separate from collision Begin/End events. The high-level
Vehicle Damage policy applies that estimate only to known native vehicles
and rejects invalid energy.

Missing: actual post-solve impulses, sustained crush/parts/tire breakage,
damage persistence/replication and reliable per-contact energy sharing
between multiple simultaneous contacts.

## Actual acceptance evidence

- Eight focused CTests: **8/8 PASS**, covering native, Dynamics/Cabin,
  vehicle XML, traffic/lane/signal/LOD, Jolt seat and estimated impacts.
- Jolt integration: one physical car, **3 passengers**, 360 variable-rate
  frame samples, steering, independent Pawn control rejected while seated,
  collision-free egress and collision-blocked egress.
- Max seat drift in the synthetic integration: **0.000004 m**.
- CPU Jolt physics-step timing on this environment (360 samples):
  **p50 0.1049 ms, p95 0.4213 ms, p99 0.4362 ms**.
  These are NOT overall game frame times, NOT GPU timings and NOT
  a reproducible performance claim for KaylaNightCity.
- Jolt DLL build and runtime C++ compilation: PASS.
- Vehicle SDK `node --check`: PASS; repository `git diff --check`: PASS
  (Windows line-ending normalization warnings only).
- Full **Player and Qt Editor builds PASS** after the current changes. Earlier,
  an intermediate link encountered a Windows lock on `AssetManager.dll`;
  a later complete build succeeded without forced unload.
- `northstarcpp_native_vehicle_scene` **FAIL/BLOCKED**:
  current `Projects/KaylaNightCity/main.nscn` lacks the exact authored
  entity `Mahir MT28 - Native Vehicle` required by the smoke test. The
  reference rig exists; do not claim the bus's 3-km run passed.
- No production `dist` installation, commit or push.

## Remaining P0/P1 production work

1. Restore/map the actual MT28 scene object in KaylaNightCity, with physical
   ground and road collision data; test 3 km driving with several passengers,
   turns, uneven terrain, emergency braking and streaming sector boundaries.
2. Implement authored character skeletal clips and animation event markers
   for approach, door reservation/opening, seat alignment, sit/stand and safe
   egress. The current seat API performs physical attach/exit but animated
   entrance/exit task sequencing is **not** completed.
3. Full signal conflict/right-of-way graph and pedestrian-aware collision
   prediction; real adaptive overtaking, lane-change planning and emergency
   vehicle behaviour; profile at population scale.
4. Verify Vulkan/D3D12 GPU render interpolation, frame capture and camera
   behavior under portal/teleport/sector swap; reset snapshots on hard cuts.
5. Implement authoritative post-solver impact telemetry if provided by an
   appropriate extension; calibrate damage thresholds for trucks/buses and
   highly massive tracked cities.
6. Measure whole-frame CPU/GPU p50/p95/p99, 1% lows, per-frame upload
   traffic, streaming spikes and system performance in the actual scene.

These tests only establish an isolated baseline. Full engine parity with the
reference archive has NOT been claimed.
