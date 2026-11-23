# NorthStarCpp — Vehicles reference audit / engine.vehicle handling v4
Date: 2026-11-18. Scope: independent engineering review and working authoring milestone.
Archive: Vehicles(1).zip (110 regular files: 48 .cpp, 47 .h, 12 .psc; 2 directories).
**No source code from the external reference has been copied into NorthStarCpp.**

## Reference inventory and architectural observations

The archive contains a comprehensive vehicle gameplay domain:
- `VehicleFactory`, `Vehicle`, `Automobile`, `Bike`, `Bmx`, `Boat`, `Heli`,
  `Planes`, `Submarine`, `Trailer`, `train`, `AmphibiousAutomobile`.
- `handlingMgr`, `Transmission`, `wheel`, `WheelRendering`: handling definitions,
  gears, engine behaviour, independently computed wheel forces and vehicle presentation.
- `vehicleDamage`, `VehicleGadgets`, `door`, `vehicleLightSwitch`,
  `VehicleLightAsyncMgr`: separate damage, equipment, articulation and lights.
- `vehiclepopulation`, `cargen`, `virtualroad` and `Metadata/AIHandlingInfo`:
  traffic spawn policy, road information and AI driving tuning.
- `Metadata/VehicleLayoutInfo`, `VehicleSeatInfo`, `VehicleEntryPointInfo`,
  `VehicleEntryInfo`, `VehicleMetadataManager`: seats, entry/exit points,
  animation sets, driver/occupant behaviour and reference tables.
- `Metadata/HandlingInfo.psc`: 15 named structures and 247 direct named fields;
  vehicle-specific handling subclasses cover marine, air, motorcycle, car, train,
  trailer and additional mechanical subsystems.

What is stronger in the reference: broad vehicle class coverage; separated vehicle
metadata; multiple detailed handling profiles; gear/engine, wheel, damage, gadgets,
seat/entry, visual and traffic policy interoperability. Its original classes and
dependencies are not portable as-is into NorthStarCpp.

What is stronger in NorthStarCpp: replaceable `engine.vehicle` provider contracts,
independent physics provider, strongly validated project-local XML in SI units,
C++ ABI-safe structures, Jolt 6-DOF cars/8-wheel bus and tracked-city support,
V8 service, ECS identity, transaction-friendly native simulation and isolated QA.
The reference's monolithic source must not replace engine/plugin boundaries.

## Implemented in this milestone

`NorthStarVehicleRig version="4"` is a backward-compatible additive format.
Versions 2 and 3 still parse identically; ABI v1 / Dynamics v2 / Cabin v3 /
Powertrain v4 are NOT renumbered or broken.

Three optional singleton sections:
- `Identity(model,manufacturer,class)` — validated descriptive metadata.
  Classes: car, truck, bus, bike, trailer, boat, aircraft, rail, other.
  **Class does not select a specialised physics solver.**
- `Handling` — applied immediately before the provider receives the rig:
  `front_drive_bias` (0–1), `front_brake_bias` (0–1),
  `steering_factor` (0.05–1), `longitudinal_grip` (0.1–4),
  `lateral_grip` (0.1–4), `spring_factor` (0.1–4),
  `damper_factor` (0.1–4), `air_drag_factor` (0.1–4),
  `rolling_factor` (0.1–4).
- `Traffic` — validated **authoring-only** metadata:
  `cruise_speed_mps` (0–90), `minimum_gap_m` (0.1–100),
  `headway_seconds` (0.2–10), `comfortable_brake_mps2` (0.1–20),
  `obey_signals` and `allow_overtake` (binary).

Handling is a compile/parse-time rig adapter, NOT a replacement for live runtime
tuning. It finds front/rear wheel groups from authored longitudinal mount
positions (no reliance on wheel list order), distributes total axle drive/brake
shares and scales steering, tire grip, suspension, aerodynamic drag and rolling
resistance. It rejects non-finite input, impossible axles and values outside
the underlying wheel/rig ABI bounds rather than silently accepting them.
The existing Jolt vehicle implementation reads these same wheel rig coefficients
for differentials, wheel brake torque, suspension stiffness/damping and steering.
Dynamic grip in the Jolt provider still follows its native nonlinear tyre curves:
the direct friction-grip multipliers are effective for native tyre mode, but their
Jolt tyre-curve parity requires separate calibration/validation.

Example authoring file (do not overwrite the canonical demo):
`Projects/KaylaNightCity/vehicles/mahir_mt28_handling_v4_example.nvehicle`.
The canonical MT28 v2 file and existing powertrain v3 example are preserved.
Tracked, CI-safe test fixture: `tests/fixtures/mahir_mt28_handling_v4.nvehicle`.
Project example is under the Git-ignored `Projects/` tree by policy.

Files changed/added:
- `engine/northstarcpp/modules/host/vehicle_rig_xml.hpp`
- `engine/northstarcpp/modules/host/vehicle_rig_xml.cpp`
- `engine/northstarcpp/modules/host/vehicle_rig_handling.hpp` (new)
- `engine/northstarcpp/modules/host/vehicle_rig_metadata_xml.hpp` (new)
- `engine/northstarcpp/modules/physics/jolt/jolt_vehicle_methods.inc` (normalize per-wheel brake torque by total brake weight; preserves total braking under front/rear bias)
- `engine/northstarcpp/modules/editor/window_vehicle_runtime.inc` (identity,
  handling log and warning for authoring-only Traffic settings)
- `tests/vehicle_rig_xml_smoke.cpp` (positive and negative v4 tests)
- `engine/northstarcpp/CMakeLists.txt` (new CTest registration)
- `Projects/KaylaNightCity/vehicles/mahir_mt28_handling_v4_example.nvehicle` (new; Git-ignored project file)
- `tests/fixtures/mahir_mt28_handling_v4.nvehicle` (new tracked regression fixture)

## Domain readiness / next integration gates

| Area | NorthStarCpp at this milestone | Reference advantage | Next delivery |
| --- | --- | --- | --- |
| Common chassis / cars / bus | Jolt constraint + native kinematic fallback | More handling variants | Validate per-axle handling in Jolt GPU scene |
| Engine / transmission | Independent Powertrain ABI v4; flat native | Wider powertrain, turbo and advanced differential modes | Jolt Powertrain integration without split authority |
| Wheels / suspension | Multi-wheel, contact, ABS/TCS | More wear, deformation and wheel-specific options | Tire/road friction profile, wet grip, debug graph |
| Seats / occupants | Stable IDs, socket telemetry, limited visual sync | Full entry/exit animation/layout definitions | Authoritative parent-relative passenger transform and animation graph |
| Doors / access | Cabin ABI v3 timed hinges | Detailed access reservations and animation interlocks | Stateful boarding, door occupancy zones and collisions |
| Damage | Minimal collision response in native model | Full damage/heat/engine/parts hierarchy | Independent Damage provider and state replication |
| Lighting / extras | Partial/general rendering | Lighting modes, gadgets, component options | Vehicle light/attachment contracts |
| AI / traffic | Basic waypoint and obstacle braking | Spawn, population, lane and AI tuning | Lane graph, signals, avoidance, Traffic profile binding |
| Bikes / boats / flight / rail | No mature specialised physics provider | Dedicated solvers and per-class tuning | Replaceable mode-specific vehicle dynamics providers |
| Large moving city / passengers | Mass-bearing Jolt chassis; city contact model | Reference not designed specifically for moving cities | Stable shared motion space, velocity inheritance, sector residency |

## Required passenger / platform motion design

Do NOT push both an independent NPC physics motor and a vehicle-owned seat
transform every frame. Assign one motion authority while seated. Store occupant
pose as a local-space transform relative to the *authoritative* Jolt vehicle body.
Update the physics body at a fixed timestep; update attached occupants on the
same simulation snapshot before rendering; inherit chassis linear and angular
velocity when detaching. Render interpolation must use the same two physics
snapshots for vehicle, passengers, camera and cargo. Avoid collision between
seat occupants and the vehicle hull while attached. Never implement "follow
the current vehicle position" chasing with separate smoothing state. This is
a design requirement, not a claim that it was implemented by this milestone.

## Verification (executed on Windows workspace)

- `cmake --preset release`: PASS.
- `cmake --build out/build --target northstarcpp_vehicle_rig_xml_smoke`: PASS.
- `cmake --build out/build --target northstarcpp_vehicle_native northstarcpp_vehicle_native_smoke northstarcpp_vehicle_dynamics_smoke northstarcpp_vehicle_cabin_smoke`: PASS.
- CTest: `northstarcpp_vehicle_native`, `northstarcpp_vehicle_dynamics`,
  `northstarcpp_vehicle_cabin`, `northstarcpp_vehicle_rig_xml` and
  `northstarcpp_vehicle_rig_xml_v4`: **5/5 PASS**.
- Additional `northstarcpp_physics_jolt` and `northstarcpp_jolt_vehicle_abi_smoke` build: PASS;
  Jolt ABI CTest: **1/1 PASS** (6/6 total focused tests).
- The v4 example also passed the standalone `--v4` fixture check.
- Full Release build target `northstarcpp_editor_qt` (including Player and Vulkan provider): PASS.
- GPU scene driving QA, p95/p99 and large moving-city passenger stability are
  **not yet verified**.
- Production distribution, installed DLLs, Git commit and push **not performed**.

The user-provided archive is an architectural study and metadata reference,
not a dependency or a license grant to redistribute third-party engine code.
