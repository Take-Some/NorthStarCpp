# NPC navigation and groups

NorthStar's native AI controller, runtime navigation mesh, crowd steering, and
Jolt motor own NPC movement. Gameplay scripts issue goals and manage group
membership through `NorthStar.modules.engine.Navigation`.

**Initial NPC update verification (2026-11-28):** the native Player build and API archive
repack succeeded. All **9 selected CTest checks passed** after the authored-collider
probe integration (exit code 0; 0 failures; 0.70 seconds for the test run).

| Selected check | Result |
| --- | --- |
| Navigation SDK delegation, validation, and capability handling | Passed |
| Real V8/Jolt three-Pawn group initialization and teardown | Passed |
| Crowd steering | Passed |
| Runtime navmesh and pathfinding regressions | Passed |
| Group membership and leader lifecycle | Passed |
| Column leader history | Passed |
| Authored collider dimensions and navigation probes | Passed |
| Gameplay controller framework | Passed |
| Actual Jolt NPC movement and stopping | Passed |

Two broader SDK gates fail independently of this update. They were reproduced
with the original navigation implementation substituted in memory: the parity
audit is missing the `SkyWeatherAudio` TypeScript class, and the adapter boundary
audit reports `character/endorphin.js:201` accessing `engine.physics` outside its
owning adapter. The updated parity audit checks 18 critical contracts (11 before
this update), without a navigation contract error.

The `NPCTrainingYard` sample is available in the sibling
`../Projects/NPCTrainingYard` workspace. The current scene uses five original
textured, skinned humanoid NPCs. Its real D3D12 Player run passed all
13 gameplay checks over 30.046 simulation seconds, including actual movement
around the east barrier, formation changes, scout detachment, leader promotion,
stopping, blocked-goal reporting, regrouping recovery and a close character
camera. Across 147 sampled observations, obstacle penetration and stopped
horizontal drift were both zero.

A separate renderer-socket check passed for all five NPCs over 14.987 simulation
seconds. Their feet articulated while moving, and their anatomical torso
forward direction agreed with actual physical velocity in every sampled
steady-moving pose. Median direction cosines ranged from 0.974 to 0.999.
The navmesh, native runtime and Jolt/visual-yaw CTests passed after the facing
integration. Current detailed evidence is retained with the project.

The unattended real-character patrol also passed after 39.216 simulation
seconds. The leader completed B, C, D and A; all five NPCs progressed around
the central collider, recovered from waits, and remained on the floor without
measured obstacle penetration. The longest observed navigation wait was
3.865 seconds. The observer chunks its reports to respect the native logger’s
8 KiB message limit; navigation assertions and deadlines remain unchanged.

That scene acceptance exposed and fixed two integration gaps: nonlocal
CharacterMotors now initialize before the first physics tick and retain an
upright Jolt body; route following checks the actual Pawn-to-next-waypoint
connector and avoids probing or coasting beyond a retained corner. Collision
queries also reject near-endpoint penetration. The expanded navmesh, native
binding, and Jolt motor CTests all passed after these fixes. Moving obstacle
acceptance and large-crowd performance remain separate work.

## Runnable demonstration

Open `../Projects/NPCTrainingYard/run.cmd` from the engine workspace layout,
or open its project folder in the Project Browser. It starts a five-NPC patrol
automatically, using five existing textured humanoid variants:
`female_urban_01`, `female_casual_02`, `female_corporate_01`,
`female_punk_01` and `female_streetworn_01`. Each uses a native YDD skinned model,
a compatible 71-joint YMT skeleton, original YMAT/YTD materials and textures,
and shared idle/walk/run YCD clips. The project resolves the original files
from the engine's `sharedAssets` library. Its `ASSET_MANIFEST.json` pins
29 dependencies totaling 84,635,235 bytes; no character assets are copied or
downloaded by the demo.

Keys 1-3 change formation, 4 detaches the scout, 5 regroups,
6 removes the current leader, 7 stops/resumes, 8 requests a blocked target,
and 9 resumes patrol. C cycles through the default Squad tracking camera,
a close Character view of the current leader, and the full-yard Overview.
The project README contains the complete walkthrough.

Each NPC's hidden gameplay Pawn owns its explicit capsule collider and
CharacterMotor. A direct skeletal-mesh child follows the physical feet
position, and native AI chooses locomotion clips from measured post-physics
movement. Visual facing is applied only to the render scene: the child follows
the NPC heading while retaining its authored yaw offset relative to the Pawn.
The model's pitch, roll, scale and imported skeletal basis are preserved.
Asset-specific forward-axis corrections belong to that authored offset;
visual turning does not rotate or teleport the physical Pawn.

For these five humanoid rigs, anatomical forward is local −Z while motor
forward is +Z. The sample authors Pawn yaw 90° and mesh yaw 270°, preserving
the required 180° relative correction during native visual turning. Other
assets retain their own authored correction rather than inheriting this one.

Column formation supplies moving destinations from the leader's recent path.
Each follower independently routes to its current destination and can take a
safe local shortcut. Formation spacing is a target, not a rigid physical
constraint or exact replay of every leader coordinate. The HUD exposes
transient waiting and recovery while followers plan, yield or retry.

`NPCTrainingYard.snapshot()` returns each actor's physical position and native
navigation status, plus `visual: {id, index, variant}` for its skeletal mesh.
It also reports `cameraMode` and the current group.

Asset integrity and isolated rendered checks are reproducible from that
project, one runner at a time:

```text
python tools/verify_assets.py --engine-root ../../NorthStarCpp
python tools/verify_runtime.py --engine-root ../../NorthStarCpp
python tools/verify_patrol.py --engine-root ../../NorthStarCpp
python tools/verify_skeletons.py --engine-root ../../NorthStarCpp
```

The gameplay runner exercises the commands; the passive runner observes the
ordinary full patrol. The skeletal observer spawns script-owned, mass-zero,
noncolliding 0.5 mm runtime probes in a temporary session and queries the
actual rendered foot, toe and shoulder joints. It measures articulated gait
and compares anatomically calibrated facing with physical velocity during
steady movement, without overriding the native clips or patrol commands.
Reports and captures identify the current real-character scene and retain
their original runtime evidence paths.

## Requirements

- Run inside an active scripted project with the Jolt AI motor available.
- Use a valid Pawn with a stable scene ID. IDs are decimal **strings**, from
  `"1"` through `"18446744073709551615"`; JavaScript numbers can lose ID precision.
- `moveTo` and group followers require NPC Pawns that are not currently
  controlled by the player. A group leader may be the player-controlled Pawn.
- Ensure the scene has collision surfaces and traversable floor geometry.
  A visual mesh without suitable collision does not create a walkable route.

The high-level API accepts an ID string or a live `Entity` /
`AuthoredEntityHandle`. A handle marked `alive: false` is rejected.

## Create and move a group

Replace the example IDs with existing Pawns in your scene:

```javascript
const { Navigation } = NorthStar.modules.engine;

Navigation.setGroup("10", ["11", "12", "13"], {
    formation: "column",
    spacing: 1.6
});

// An NPC leader's independent movement command drives the group.
Navigation.moveTo("10", { x: 15, y: 0, z: 25 });
```

`setGroup` replaces the leader's ordered follower roster. A group supports at
most eight followers, excluding its leader. Each Pawn can belong to only one
group, as either a leader or a follower. Duplicate IDs, leader/follower overlap,
and membership in another group are rejected before the requested roster is
published. Call `removeFromGroup` or `disbandGroup` explicitly before transferring
a Pawn between groups.

Reapplying an unchanged roster preserves active following routes. Changing the
roster, formation, or spacing updates affected follower slots. Spacing is in
metres and must be finite within `1..8`.

| Formation | Follower destinations |
| --- | --- |
| `column` | Samples the leader's recent path, preserving turns before routing each follower to its assigned distance behind the leader. |
| `pairs` | Alternating left/right slots in rows behind the leader. |
| `wedge` | Alternating left/right slots that spread farther outward in each row. |

Column history is bounded to 128 observations and 80 metres. It resets when
the leader changes or moves more than 20 metres between observations. When the
recorded history is too short, the oldest heading extends the formation target;
that target must still pass normal pathfinding. History is a source of goals,
not permission to move through obstacles.

## Membership and leader lifecycle

```javascript
const group = Navigation.getGroup("12");
// null, or { leader: "10", followers: ["11", "12", "13"],
//            formation: "column", spacing: 1.6 }

Navigation.removeFromGroup("12"); // Remove only this member.
Navigation.disbandGroup("11");   // Disband the group containing this member.
// Equivalent when the current leader is known:
Navigation.setGroup("10", []);
```

Membership is reconciled against live Pawn entities before group updates and
group queries. Despawns and invalid Pawns are removed. If the leader disappears
or is explicitly removed, the first surviving follower in roster order becomes
the new leader. If only one Pawn remains, the group dissolves; that Pawn remains
in the scene. Leadership changes do not copy the removed leader's independent
movement command. Issue a new goal to the surviving leader when the gameplay
task requires it.

`getGroup` accepts either a leader or a follower ID and returns a native snapshot.
Use a surviving member's ID to discover the current leader after a removal.
`removeFromGroup` and `disbandGroup` return `false` when the supplied Pawn is
already ungrouped.

An individual `moveTo` or `stop` command detaches a **follower**. The same commands
on a leader keep its group intact. Disbanding stops group following; it does not
cancel the leader's independent movement goal. Player possession detaches an
NPC follower so the native AI motor does not compete with player input.

## Inspect navigation state

```javascript
const navigation = Navigation.status("11");

if (navigation.state === "arrived") {
    // Advance the gameplay task.
} else if (navigation.state === "blocked") {
    // Show feedback or decide whether to stop/replace this command.
}
```

| Field | Meaning |
| --- | --- |
| `state` | `idle`, `waiting`, `moving`, `blocked`, `arrived`, or `paused`. |
| `hasGoal` | The controller has an outstanding movement command. |
| `partial` | The current route covers a local portion of a longer journey. |
| `waypointIndex` | Zero-based current waypoint index, bounded by the waypoint count. |
| `waypointCount` | Number of waypoints currently held by the native controller. |
| `goal` | Current requested `{x, y, z}` destination, or `null` without a goal. |

`waiting` includes queued or in-progress navigation work. `blocked` includes a
failed route waiting to retry or movement blocked by local steering. `paused`
includes script pause or a seated vehicle occupant. `arrived` is completion of
an actual movement command; `idle` also covers Pawns without an AI controller.

For compatibility, `Navigation.isMoving(entity)` means **an outstanding goal**,
including planning and blocked states. It is not a velocity measurement and is
not sufficient to diagnose stalled navigation. Use `status` for that distinction.

## Pathfinding and recovery

Navigation builds a bounded local walkability lattice from physics surfaces,
then finds a route through connected walkable cells. Raster work is spread over
ticks, with up to 72 cells per tick and 24 cells per Pawn; one ready route is
scheduled per tick. Long journeys may produce partial routes and continue with
another local build as the Pawn advances.

The planner checks start connections, diagonal clearance, and the final
connection to the requested goal. Incomplete rasters cannot produce a route.
Missing floor or blocked geometry does not become an unchecked straight-line
fallback. Movement remains a Jolt motor intent rather than direct Pawn
teleportation. Local crowd steering and obstruction/stall handling may slow,
stop, or replan movement.

NPC sphere probes and crowd footprints now use the authored collider dimensions
and offsets. The standard 0.65-metre-wide capsule uses a 0.325-metre radius;
rendered object size no longer substitutes for that NPC's crowd footprint.
There are at most three vertical sphere probes per segment. These are bounded
approximations rather than exact capsule/box sweeps. Boxes use a conservative horizontal
envelope, which may reject a usable low-ceiling route. Cooked mesh or convex-hull
colliders without proven primitive bounds stop navigation; use an authored
primitive Pawn collider for this navigation path.

Failed route attempts back off for `1.5`, `3`, `4.5`, then `6` seconds; subsequent
failures keep the six-second delay. This bounds retry frequency, not the total
number of retries. A blocked command remains active until it succeeds, is
stopped/replaced, or loses its controller. Gameplay may impose its own task
deadline and call `Navigation.stop` when appropriate.

This implementation provides local runtime navigation. It does not add a
prebaked global navmesh, off-mesh jump/climb links, elevator scheduling, combat
behavior, or persistent serialized group tasks. Group state belongs to the
current runtime scene and is cleared during scene teardown, including commands
issued by stop callbacks. Failed script reload restores the prior NPC controllers,
groups, trails, and animation overrides; its motor intents resume on the next tick.

## Source and verification entrypoints

- Native group ownership: `engine/northstarcpp/modules/api/include/northstarcpp/navigation_groups.hpp`
- Column leader history: `engine/northstarcpp/modules/api/include/northstarcpp/navigation_trail.hpp`
- Authored collider probes: `engine/northstarcpp/modules/api/include/northstarcpp/navigation_agent.hpp`
- Planner: `engine/northstarcpp/modules/api/include/northstarcpp/navigation_navmesh.hpp`
- Checked waypoint following: `engine/northstarcpp/modules/api/include/northstarcpp/navigation_waypoints.hpp`
- Render-only skeletal-child facing: `engine/northstarcpp/modules/api/include/northstarcpp/npc_visual_facing.hpp`
- Runtime integration: `engine/northstarcpp/modules/editor/window_runtime_ai_controllers.inc`
- Native bindings: `engine/northstarcpp/modules/editor/window_script_navigation_bindings.inc`
- Public adapter: `engine/northstarcpp/resources/sharedAssets/api/navigation/navigation.js`
- Native tests: `tests/navigation_groups_smoke.cpp`, `tests/navigation_trail_smoke.cpp`, `tests/navigation_agent_smoke.cpp`, and `tests/navigation_navmesh_smoke.cpp`
- Real runtime binding fixture: `tests/player_npc_navigation_runtime_smoke.py` (registered as `northstarcpp_npc_navigation_runtime`)
- Real Jolt motor acceptance: `northstarcpp_player_blueprint_physics`
- SDK tests: `tests/engine_api_navigation_smoke.cjs`, `tests/engine_api_adapter_boundaries_smoke.cjs`, and `tests/engine_api_three_layer_parity_smoke.cjs`

After changing the SDK fragment, compose its generated entrypoint before running
JavaScript integration checks:

```text
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api
node tests/engine_api_navigation_smoke.cjs
node tests/engine_api_adapter_boundaries_smoke.cjs
node tests/engine_api_three_layer_parity_smoke.cjs
```

The parity audit reads the navigation include only when the compiled host binding
coordinator includes it. All eight native navigation methods are checked across
the generated SDK, TypeScript declarations, and native binding inventory.

## Focused verification commands

Build the runtime and regression executables on the existing Windows toolchain:

```text
cmake --build out/build --target northstarcpp_player northstarcpp_navigation_navmesh_smoke northstarcpp_navigation_crowd_smoke northstarcpp_navigation_groups_smoke northstarcpp_navigation_trail_smoke northstarcpp_navigation_agent_smoke northstarcpp_gameplay_framework_smoke northstarcpp_player_blueprint_physics_smoke --parallel 4
ctest --test-dir out/build --output-on-failure -R "^northstarcpp_(navigation_(navmesh|crowd|groups|trail|agent)|gameplay_framework|player_blueprint_physics|npc_navigation_runtime|engine_api_navigation_smoke)$"
```

The selected CTest group contains nine tests. The native runtime fixture creates
and removes its own three-Pawn project; it does not load a user's gameplay scene.
The broader SDK audits above remain useful independent release checks and their
baseline failures are recorded in the verification state at the top of this guide.
