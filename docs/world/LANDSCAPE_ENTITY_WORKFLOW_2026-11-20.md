# NorthStar — Landscape Entity workflow (implementation checkpoint)

Date: 2026-11-20. Independent C++ implementation informed by public architectural study of Unreal Engine 5.3.2, with no Unreal code copied.

## 1. Create Landscape

Open a saved Scene V3 in Qt Editor, then **Tools → Terrain & Landscape Studio → Manage | Create & Place Landscape**. Configure:

- Scene actor name (used for terrain asset slug)
- Components X / Z (finite footprint)
- Width of an individual component in meters
- Render quads per component
- Procedural / Flat base height source
- Base YMAT reference
- World XYZ and yaw angle

The asset is created in `assets/streaming/landscapes/<name>.nterrain.xml` and project bootstrap `assets/streaming/procedural_terrain.json` is updated.

## 2. Placement Preview

Viewport holds **transient** `landscape_placement_`: extents, world pose and callback. Pressing LMB on a surface moves the proposed placement; camera flight remains RMB. The native GPU viewport draws an unsaved outline by composing temporary cyan scene geometry during submission. No Scene record, Undo checkpoint or asset mutation is emitted until the Create action.

The CPU/proxy fallback 3D outline and true on-surface brush overlay have not yet been hardware-verified and are not production acceptance claims.

## 3. Scene Entity & persistence

`world::LandscapeDefinition` is serialized as Scene V3 component:

- type: `engine.world.landscape`, component version 1;
- owning actor: stable `SceneNode::id`, transform (position, yaw);
- asset: project-local `.nterrain.xml`;
- YMAT: `materials/...ymat@...`;
- finite dimensions and bounded TerrainConfig.

The Qt editor creates SceneObject + SceneComponentBlob through **one** `IEditorCommandsApi` batch (`create_actor`, `create_component`). Ctrl+S persists the Scene V3 document using the existing save pipeline. Only one Landscape is supported by the current Player; UI rejects additional Landscape entities. Unrecognized scene component types remain opaque via the normal Scene component registry.

## 4. Sculpt & Paint

Both the 2D TerrainCanvas and the native Qt 3D Viewport call the **same** `TerrainEditDocument::apply()`. Viewport uses ray/heightfield intersection against the current authored surface; world positions are converted to landscape-local coordinates before brush application. Brushes include Raise, Lower, Flatten, Smooth, Noise, Paint and foliage scatter/erase.

Mouse-down starts a single Undo checkpoint, all intermediate stamps share it, mouse-up/focus loss ends the stroke. The stroke history currently resides inside Terrain Studio (not the shared scene+asset Undo service). This distinction matters for global Ctrl+Z acceptance.

Icons: `engine/northstarcpp/resources/icons/terrain/{raise,lower,flatten,smooth,noise}.png`.

## 5. Runtime geometry and Jolt

`TerrainConfig` now supports a finite component grid, pose origin and yaw; `TerrainProvider` transforms all height/collision/render samples between landscape-local and world coordinates. `TerrainStreamer` crops resident chunks to finite bounds, and `TerrainAsyncStreamer` computes local chunk focus using the same transform. Both render geometry and Jolt mesh sample the same height function.

Player reads `engine.world.landscape` from the authored scene, takes the owner transform and XML asset, and overrides legacy project config. For finite landscapes Player prefers the controlled Pawn as streaming focus, rather than the stationary Landscape actor.

XML hot-reload:
- Poll file timestamps at a bounded cadence, parse and validate the next immutable revision;
- Diff height/splat grids and mark changed local rectangle (+ border padding);
- Rebuild only overlapping resident chunks on the existing streamers; unchanged resident keys remain stable;
- `TerrainDelta::collision_dirty` distinguishes height geometry change from a paint-only mesh update;
- Jolt recooks affected colliders, but not paint-only or LOD-only updates;
- On malformed XML, log a warning and retain the previous revision.

Changes to the terrain bootstrap JSON still trigger a full streaming reload. An in-flight async terrain task may be joined during explicit document replacement to guarantee revision lifetime safety.

## 6. Test results

- `northstarcpp_terrain_authoring` PASS: XML brush roundtrip, finite landscape extents, rotated placement transforms, world-space collision parity, partial height/weight invalidation and Jolt recook flags, component XML serialization.
- `northstarcpp_qt_terrain_studio` PASS: offscreen 2D sculpt/save plus new Manage button and creation callback, finite config and XML asset.
- `northstarcpp_world_foundation` PASS.
- `northstarcpp_player` build PASS.
- Editor compile succeeded after source changes; full `northstarcpp_editor_qt.exe` relink intermittently blocked by Windows `Permission denied` because the EXE was open/locked. This is a binary output lock, not a known C++ compilation error. Do not kill a user's running editor to force overwrite.

No commit or push was performed. No production dist was installed.

## 7. Explicit remaining production work

1. Dedicated finite Landscape visual inspector and full actor property editing. **Selecting an existing Scene V3 Landscape and reopening its own XML asset is now implemented and covered by an offscreen GUI test**, but full property and multi-actor synchronization remains incomplete.
2. Render/physics resource keying for **multiple** independent landscapes in one scene.
3. GPU YMAT four-way material blending (CPU splat weights already exist, native renderer still uses one YMAT ref).
4. GPU instanced foliage placement/density/LOD/culling; XML foliage markers are not renderable vegetation yet.
5. Full editor-wide scene/asset Undo integration, atomic multi-file persistence, save/reload test of Scene V3 and active session, bounded selection GPU picking and placement outline readback.
6. GPU/physics live hardware validation in a production-size world; frustum, LOD seams, build memory, frame time and Jolt collision tests.
7. Terrain culling and Jolt physics recook with render upload fences, navmesh and foliage reprojection; `TerrainAsyncStreamer::replace_edits` currently joins an in-flight task at explicit reload, which should move to revisioned background job cancellation.

The source remains a staged but concrete feature, not full Unreal Landscape parity.
