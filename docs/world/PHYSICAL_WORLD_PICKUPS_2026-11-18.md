# NorthStarCpp — physical world pickups and hover prompts (2026-11-18)

## Contract

`PickupSystem` is an engine-script service, not a weapon-only inventory.
A pickup is a **real scene entity** with Jolt physics and collision while it
is present in the world. Prefab pickups use `physics:"authored"`; authored
prefabs must have a positive root mass and enabled collision. Lightweight
non-prefab items use `mass:0.5` kg by default (configurable via the pickup
definition) and `collision:true`.

Dynamic pickup positions are tracked from the live Entity and used to update
the spatial index. When a sector streams out, the most recently observed
physical position is retained for the next streamed spawn. Note: angular
velocity and linear velocity are not yet serialized through streaming.

For `mode:"interact"`, an unobstructed camera-centred physics sweep targets
exactly one real world entity. The native physics hit must identify a pickup
root or a prefab child; proximity alone never authorizes pressing E.
`focusedId` exposes the current target ID (null when there is none).
Interaction requires the target to be within its configured radius.
A failed inventory grant leaves the world pickup available.

The tooltip is rendered by the shared `engine.ui` root and is mounted only
while a pickup is targeted. It shows the configured key label, action and item
name. Losing focus, pausing, collecting or uninstalling removes the prompt.
Each PickupSystem instance uses its own UI layer.

`mode:"touch"` remains available for legacy automatic resource collection;
these pickups also have physics but do not show an interaction prompt.

## Example: general inventory item

```js
import { PickupSystem, Player } from "@northstar/engine";

const pickup = new PickupSystem({
    inventory: Player.inventory,
    promptKey: "E",
    spawnRange: 24
});
pickup.define("healing.bandage", {
    name: "Бинт",
    hint: "Подобрать",
    mode: "interact",
    radius: 2.0,
    mass: 0.25,
    size: 0.24,
    color: 0xdcc5a3,
    reward: {kind: "item", id: "bandage", count: 1}
});
pickup.place("medkit001", "healing.bandage", {x: 3, y: 1, z: 5});
pickup.install(); // Invoke during scene startup; dispose on scene stop.
```

For prefab assets, supply `prefab:"prefabs/items/example.nprefab"`.
The prefab's original mass and collision determine Jolt behaviour.
For weapons, the project's `grant` callback transfers the weapon instance
to `Player.inventory` and optionally equips it via `Engine.Weapon`.
This avoids a separate `weapon.inventory` container.

## Coverage

- `node tests/pickup_system_smoke.cjs`: positive mass, collision, focus,
  occlusion, E edge, full inventory, respawn, cell migration, streaming, cleanup.
- `node tests/abby_pistol_demo_smoke.cjs`: authored pistol world physics mode,
  hover text, miss does not collect, E pickup, Player.inventory and equipment.
- `python tools/dev/compose_northstar_bootstrap.py --root
  engine/northstarcpp/resources/sharedAssets/api --verify`:
  canonical manifest/bootstrap parity.

The native Jolt/Vulkan player requires independent live visual/physics
acceptance; JavaScript smoke tests cannot establish GPU correctness.


## Live prefab and physics provider acceptance (2026-11-18)

NorthStarCpp seals its shared API bootstrap in the Player binary. Updating
the source alone does not replace the embedded old static PickupSystem.

AbbyPistolDemo spawns a 0.65 kg Jolt body with 0.30 m collider size and
full original pistol visual size (0.30 * authored visual scale 3.333333333
= 1.00). This applies to world and equipped instances, preserving the
skeleton grip and sight geometry. Initial pitch 90 degrees rotates the real
rigid body. Jolt exposes a separate optional BodyOrientation ABI; other providers
without this capability retain a physical pickup and issue a warning instead
of silently deleting the object.

A native pre-render startup probe confirmed: Pistol, mass 0.65, size 0.30,
x 0.45, y 0.85, z -6.25 in the sample project's authored world.
The isolated native Jolt acceptance confirms rotation, gravity, settling,
collision queries and removal. Final visual position and model/ground pivot
alignment remain a Vulkan/D3D12 GPU acceptance step.
