# NorthStar Landscape Mode — UE 5.3.2 parity ledger

**Implementation checkpoint:** 2026-11-20. NorthStar 0.8.0-alpha.  
**Reference:** https://github.com/Mccrae123/Unreal-Engine-5.3.2, branch `release`, read only.  
**Licensing:** UE source remains Epic EULA-licensed. No proprietary Epic source, assets, class definitions, or shaders were copied into NorthStar. Functionality below is independently implemented using NorthStar APIs.

## Architecture

Unreal concept | NorthStar equivalent | Status
--- | --- | ---
ALandscape / Landscape Actor | Scene V3 actor + `engine.world.landscape` SceneComponentBlob | Implemented
Landscape creation workflow | Tools → **Landscape Mode** (Shift+2), Manage → Create Landscape Entity | Implemented
Landscape transform / placement | Scene actor XYZ + yaw, transient native GPU placement footprint | Implemented; hardware visual acceptance pending
ULandscapeComponent grid | `TerrainConfig` finite grid, `TerrainProvider`, `TerrainStreamer` | Implemented (NorthStar resolutions)
Landscape Manage Add/Delete component | Sparse disabled component mask in `.nterrain.xml` | Implemented
Manage select + viewport click | 2D overview and 3D terrain ray hit → component selection | Implemented
Sculpt brushes | Raise, Lower, Flatten, Smooth, Noise | Implemented
Sculpt edit-layer stack | Non-destructive multiple authored height layers | Not implemented
Landscape Paint | 4-slot YMAT references, CPU splat weights | Data editing implemented; **GPU blending not implemented**
Foliage Edit | 4 prefab slots, deterministic placement and erase | XML editing implemented; **GPU instancing not implemented**
Landscape raw import/export | Little-endian `R16`, explicit elevation min/max | Implemented
Texture/PNG/RAW auto metadata | Format-independent heightmap import | Not implemented
Per-component LOD | TerrainStreamer LOD with skirts | Implemented
Land collision | Same terrain generator builds Jolt collision meshes | Implemented
Live terrain recook | Immutable edit snapshot, diff, dirty resident chunks, Jolt recook on geometry only | Implemented with limitations below
Multi-landscape/world partition | Multiple independently keyed terrain actors/cells | Not implemented; Player currently supports one finite Landscape per scene
Landscape splines, holes, erosion, water | Additional specialized tools/subsystems | Not implemented
Native public JS Landscape API | Typed `engine.world.landscape` authoring methods through plugin permissions | Not implemented

## New Manage Component workflow

The dockable Landscape Mode contains `Manage`, `Sculpt`, `Paint`, `Foliage` tabs and optional 2D Overview. The 3D viewport is the primary brush surface.

In **Manage** choose `Select component`, `Add / Restore component` or `Delete component`, then click the component on the 2D overview or hit its ground in the 3D viewport. Deleted components have red/dark 2D overlays. The current mask is owned by `TerrainEditDocument`, not Qt, and persisted as:

```xml
<Components>
  <Disabled x="0" z="0"/>
  <Disabled x="2" z="1"/>
</Components>
```

Backward compatibility: older `.nterrain.xml` without `Components` keeps all components enabled. XML Settings now include `finite`, `componentsX`, and `componentsZ`. Old finite assets are reconciled against their owning Scene V3 Landscape component when reopened.

The streamer crops out disabled components, evicts existing GPU chunks on deletion, and emits loaded chunks on restoration. `TerrainPhysicsBridge::apply_delta` removes obsolete Jolt chunks, and only replaces resident collision geometry when `TerrainDelta::collision_dirty` specifies actual height edits. Material-only repaints do not recook colliders.

## R16 heightmap

Raw `*.r16` is little-endian unsigned 16-bit, **no header**, row-major, X varies fastest. File dimensions must exactly match:

`samplesX = componentsX * renderQuads + 1`

`samplesZ = componentsZ * renderQuads + 1`

The importer maps `0..65535` to `Minimum height..Maximum height` in landscape-local meters, subtracts the *unedited* base terrain sampler, then atomically replaces the sparse height delta grid. Splat maps, component mask and foliage remain intact. Export samples the current authored terrain using the same mapping. A one-million-sample upper bound prevents large accidental allocations. If import dimensions or data are invalid, the TerrainEditDocument is not mutated.

## UX and test procedure

1. Open a saved Scene V3 in `northstarcpp_editor_qt.exe`.
2. Press **Shift+2** or choose **Tools → Landscape Mode**. The mode is a resizable, dockable Qt panel. Activate **Show 2D Landscape Overview** when a top-down map is needed.
3. Under Manage, enter the landscape dimensions/position, Flat or Procedural source, default YMAT. Click **Create Landscape Entity**. Confirm its placement in the 3D viewport.
4. Open the selected Landscape again after scene reload; its Scene V3 component and own `.nterrain.xml` are loaded, not the last project's unrelated terrain.
5. Choose a component tool in Manage, click a cell, Save; restart Player to verify visual and Jolt component coverage.
6. For imported terrain use **Import R16 heightmap…**, set min/max meters, supply exact dimensions. Save XML.
7. Sculpt/Paint via 3D mouse drag. A drag creates one local Undo checkpoint. Save the terrain asset with the panel's Save and scene with Ctrl+S.

## Verified targets

- `cmake --build out/build --target northstarcpp_terrain_authoring_smoke northstarcpp_qt_terrain_studio_smoke --parallel 2`
- `cmake --build out/build --target northstarcpp_editor_qt northstarcpp_player --parallel 3`
- `ctest --test-dir out/build -R 'northstarcpp_(terrain_authoring|qt_terrain_studio|world_foundation)$' --output-on-failure`

Tests cover XML mask roundtrip, finite boundaries and world rotation, component add/delete residency, differential height/material recooks, R16 import/export roundtrip, GUI Manage add/delete, and Qt dock creation/overview toggle.

## Remaining production blockers

1. Hardware GPU visual tests including placement overlay, repeated editor reopen and viewport 3D brush/selection on real surface; offscreen GUI tests cannot prove the full visual result.
2. Four-way YMAT GPU splat shader and material graph integration in both Vulkan and D3D12; `TerrainChunk::surface_weights` is currently CPU data.
3. Real foliage GPU instancing, LOD, frustum/occlusion culling, collision and spatial density semantics. XML foliage markers are not a renderer.
4. True independent landscape edit layers, visibility masks/holes, spline carving, erosion, ramp brushes and layer compositing.
5. Full Undo/Redo integration with scene/asset transaction host, transactional multi-file persistence, permissions and exposed `engine.world` scripting service.
6. Multiple landscapes and World Partition cells, collision and mesh resource ownership keyed by landscape ID. One finite Landscape per Player scene is the current cap.
7. Navmesh dirty tiles, foliage reprojection, renderer upload fences and asynchronous terrain recook that avoids waiting on an in-flight task at explicit XML reload.

**Change policy:** No commit/push. Do not overwrite running editor/dist or stage unrelated files. This is a production foundation and partial UE-like workflow, not feature-for-feature Unreal Engine Landscape parity.
