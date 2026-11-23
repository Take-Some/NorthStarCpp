# NorthStar Vehicle Assets — Scout 01

Status: implemented and verified with targeted CTest (2026-11-19).
Subsystem: `engine.vehicle`; Jolt owns rigid bodies and wheel physics.

## Canonical asset layout

- `engine/northstarcpp/resources/sharedAssets/vehicles/scout_01.nvehicle`
- `engine/northstarcpp/resources/sharedAssets/models/vehicles/scout_01_body.ydr`
- `engine/northstarcpp/resources/sharedAssets/models/vehicles/scout_01_wheel.ydr`
- `engine/northstarcpp/resources/sharedAssets/materials/vehicles/scout_01.ymat`

Run `python tools/dev/create_starter_car.py` to regenerate original, redistributable native YDR and YMAT geometry. All source geometry is newly authored; it is **not** extracted from any commercial game. The first vehicle is a modest low-poly prototype, not a production-level modeled car.

`.nvehicle` is the canonical asset, not a prefabricated scene and not JSON. V4 adds exactly one optional Visual declaration:

```xml
<Visual mesh="models/vehicles/scout_01_body.ydr"
        wheel_mesh="models/vehicles/scout_01_wheel.ydr"/>
```

Both references are validated safe virtual `models/*.ydr` paths. Legacy v2/v3/v4 rigs without Visual remain valid. Wheel coordinates and visual bindings, seats, Identity, Handling and Traffic remain defined in the same .nvehicle.

## Editor

`AssetCatalog.kind_from_extension(".nvehicle")` returns `AssetKind::vehicle`.
Qt Content Browser provides the `Vehicles` filter, a native vehicle card, and a worker-produced 320px geometry thumbnail combining the actual body and all four wheels at their configured mounts. Asset Details include mass, wheel count, seats, physics contact mode and main model reference. Double-click opens the vehicle's body mesh in the existing 3D orbit inspector. The editor never builds a substitute cube for a successful rig load.

The thumbnail can be validated independently of the running editor:

```powershell
ctest --test-dir out/build -R "^northstarcpp_qt_vehicle_thumbnail$" --output-on-failure
```

## Runtime and test scene

The VehicleSystemsTest generator authors a single `PLAYER SCOUT 01` chassis with one vehicle collision box, one visible body mesh and four collision-free wheel meshes. The native Jolt body owns 6DOF movement, suspension contacts and attached passengers. The playable Pawn remains separate and retains its stable ID.

Gameplay attaches the authored chassis:

```js
Vehicle.attach(car.index, 2.68, 38);
Vehicle.configureRig(car.index, "vehicles/scout_01.nvehicle");
const seat = Vehicle.enterDriver(car.index, Player.entityId);
Vehicle.drive(car.index, {throttle: 1, steer: 0, brake: 0});
Vehicle.exitDriver(car.index, Player.entityId);
```

Seat entry uses the first role=1 seat, blocks multiple occupants and delegates physical attachments to the physics provider. Exit first brakes, rejects speeds over 0.8 m/s, then tries both door sides using the native collision-safe egress transaction. An unsuccessful exit preserves the occupant on the vehicle; a vehicle with mounted passengers cannot be destroyed.

In `Projects/VehicleSystemsTest`, press **E** near Scout 01 to drive, **W/S** for forward/reverse/braking, **A/D** to steer, **Space** to brake, **F** to exit after stopping, and **V** for camera mode. The existing bus and AI follower car retain their individual controls.

## Verification

- `northstarcpp_starter_vehicle_asset` PASS: catalog classification, VFS rig parsing, all vehicle assets, path traversal rejection, native 4-wheel Jolt propulsion, physical controlled-Pawn attachment and safe egress.
- Measured in deterministic smoke: 898 wheel-contact samples, peak 5.886 m/s under throttle, no non-finite positions.
- `northstarcpp_qt_vehicle_thumbnail` PASS: valid non-empty render of the actual .nvehicle mesh.
- `northstarcpp_vehicle_rig_xml`, `northstarcpp_vehicle_rig_xml_v4`, `northstarcpp_vehicle_runtime_domains`, `northstarcpp_traffic_prefab` and `northstarcpp_traffic_signal_import` passed in targeted checks.
- The existing `northstarcpp_native_vehicle_scene` regression points to `Projects/KaylaNightCity/main.nscn` and expects its old `Mahir MT28 - Native Vehicle` entity. That unrelated scene fixture failed with `Missing MT28` and is **not** a passing result.

Qt Content Browser was compiled, but complete interactive Editor + Player GPU validation remains outstanding. This release does not claim fully animated car doors, all-weather tire physics, transmission audio, ownership/keys, NPC street navigation, or an automated drag-from-browser vehicle spawn workflow. The .nvehicle config is reusable and the playable scene is authored in VehicleSystemsTest.
