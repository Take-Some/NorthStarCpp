# NorthStarCpp — Vehicle System (Current Runtime)

Updated: 2026-11-20. This is the maintained entry point for the **active NorthStarCpp vehicle architecture**, not a fixed snapshot of the 2026-11-15 MT28 experiment. The original detailed measurements, file counts and test results are preserved in [Vehicle QA Snapshot (2026-11-15)](../history/VEHICLE_SYSTEM_2026-11-15_SNAPSHOT.md).

## System boundaries

The vehicle system is provider-based; an entity's gameplay logic does **not** own Jolt internals.

| Owner | Current contract / source |
| --- | --- |
| Vehicle capability | `engine.vehicle`, `engine/northstarcpp/modules/api/include/northstarcpp/vehicle_plugin.h` |
| Wheel dynamics, seats and cabin | `vehicle_dynamics_plugin.h`, `vehicle_cabin_plugin.h` in the same API include root |
| Physics adapter | `physics_vehicle_plugin.h`; selected `engine.physics` provider, with a Jolt-specific implementation |
| Native vehicle provider | `engine/northstarcpp/modules/vehicle/native/native.cpp` |
| Provider-neutral host and physics world | `engine/northstarcpp/modules/host/physics.cpp`, native vehicle adapters |
| Authored rig | `engine/northstarcpp/modules/host/vehicle_rig_xml.cpp` |
| Example project | `Projects/KaylaNightCity/` |

A physics-backed vehicle must be driven through the vehicle and physics adapter contracts. The implementation manages simulation, suspension, collider ownership, wheel state and seat/cabin data without requiring scripts or Qt tools to access a Jolt `VehicleConstraint` directly. Provider selection, compatibility and builtin/external overrides are documented in [Modules](../architecture/MODULES.md).

## Vehicle assets and editor

The authored `.nvehicle` resource describes a reusable vehicle rig; it is **not** a replacement for the scene entity, physics body or material/mesh assets. The editor and Content Browser should expose the vehicle as an asset with a preview, and create/configure scene instances via the public authoring services. For schema details, inspect the current parser and real `.nvehicle` files in project/engine assets rather than copying old project-specific numbers.

The current shared traffic-signal prefab work is described in [Traffic Signal Prefabs (2026-11-19)](SHARED_TRAFFIC_SIGNAL_PREFABS_2026-11-19.md); traffic signals are scene/gameplay actors, not vehicle-physics providers.

## Current runtime composition

```text
Project script / editor command
             |
       engine.vehicle API
             |
   Selected vehicle provider
             |
   engine.physics adapter
             |
   Jolt (when selected and supported)
             |
Scene entity / collision / render transforms
```

Project scripts own objectives, routes and local behavior; the reusable native capability owns vehicle mechanics. The source supports native vehicle dynamics, wheel state, seat/cabin control and driving prototypes, but those are not evidence that a given city route, every `.nvehicle` asset, or an animated passenger workflow has passed end-to-end QA. Inspect [Capability Registry](../CAPABILITIES.md) for precise implementation/test classification.

## Acceptance and known boundaries

The dated MT28 smoke results are retained as historical evidence, not reasserted for the present checkout. Current production verification must include a real drivable vehicle, stable contact across loaded/unloaded world sectors, passenger/controller/camera synchronization, obstacle avoidance and correct traffic-signal behavior, renderer/GPU frame capture and resource lifetime, and a clean release build. An individual physics smoke or successful `.nvehicle` parse cannot close those gates.

See [Scene V3 streaming](../world/SCENE_V3_STREAMING.md), [Qt Editor](../editor/EDITOR_WORKSPACE.md), and [Current Status](../CURRENT_STATUS.md). Run targeted vehicle/physics tests from the **same configured build** before describing a specific integration as accepted.
