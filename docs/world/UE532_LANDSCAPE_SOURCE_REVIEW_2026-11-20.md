# Unreal Engine 5.3.2 Landscape source review → NorthStar Landscape design

Date: 2026-11-20. Reference: `https://github.com/Mccrae123/Unreal-Engine-5.3.2`, branch `release`. Remote branch head verified as `3aebb45780906b05ef46e94ebc0329ceef0dfd22` during inspection.

## Scope / provenance

Source was inspected **read-only**, via targeted requests to raw GitHub source files. Unreal code, assets, engine types and implementation were **not copied** to NorthStar. Unreal Engine code is subject to the Epic EULA; this document captures architectural principles only. Official Epic documentation was cross-checked for landscape creation, components, edit layers, paint target layers and foliage instancing.

## 1. Creation and placement in UE5.3.2

**Editor**
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEditorDetailCustomization_NewLandscape.cpp` — `FLandscapeEditorDetailCustomization_NewLandscape::OnCreateButtonClicked()`, around line 995.
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEditorObject.cpp` — authoring settings.
- `Engine/Source/Editor/LandscapeEditor/Private/NewLandscapeUtils.cpp` — creation helpers.
- `Engine/Source/Editor/LandscapeEditor/Private/ActorFactoryLandscape.cpp` — editor actor creation support.

**Observed source sequence:** verify current editor world and level, check region/World Partition rules, read component and section settings, calculate extent, collect height data and material layer data, start a scoped undo transaction when appropriate, compute centered placement from location/rotation/scale, spawn an `ALandscape` actor, assign material/edit-layer capability/scale, import height and layer data, obtain `ULandscapeInfo` and update layer bookkeeping.

Size relationship seen in source:

```text
QuadsPerComponent = SectionsPerComponent * QuadsPerSection
HeightmapSamplesX = ComponentCountX * QuadsPerComponent + 1
HeightmapSamplesY = ComponentCountY * QuadsPerComponent + 1
```

World Partition regions are coordinated separately and a new unsaved map may need saving before region creation.

## 2. Editor mode and tools

- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEdMode.cpp`
  - `FEdModeLandscape::UpdateToolModes()` (around line 226) describes the **Manage / Sculpt / Paint** tool catalogs.
  - `FEdModeLandscape::LandscapeMouseTrace()` and `LandscapeTrace()` (around 1079–1232) translate a viewport ray to a landscape hit using world collision and landscape filtering.
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEdModeBrushes.cpp`
  - `FLandscapeBrush::BeginStroke()/EndStroke()` (around 25–40) bracket each stroke in a single editor transaction.
  - Circle brush logic applies distance/falloff and manages temporary brush visualization resources.
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEdModePaintTools.cpp`
  - `FLandscapeToolStrokePaint::Apply()` begins near line 165.
  - Brush yields bounded height/weight regions; tools operate against a common edit-data interface, not against the renderer.
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEdModeComponentTools.cpp`
  - add/delete/move/select landscape components are separate **Manage** tools.
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEdModeErosionTools.cpp`,
  `LandscapeEdModeRampTool.cpp`, `LandscapeEdModeSplineTools.cpp` implement other specialized tools.

## 3. Runtime data

- `Engine/Source/Runtime/Landscape/Private/Landscape.cpp`, `LandscapeProxy.cpp`: actor/proxy ownership.
- `LandscapeComponent.cpp`, `LandscapeRender.cpp`: component / render ownership.
- `LandscapeEdit.cpp`, `LandscapeEditInterface.cpp`: shared edit-data access and height/weight updates.
- `LandscapeEditLayers.cpp`: non-destructive landscape edit-layer composition and update scheduling.
- `LandscapeCollision.cpp`: per-component heightfield colliders, cooking and partial heightfield-region changes. `ULandscapeHeightfieldCollisionComponent::UpdateHeightfieldRegion()` is around line 1847.
- `LandscapeSubsystem.cpp`: per-world coordination and asynchronous work, grass and Nanite tasks.
- `LandscapeGrass.cpp`: grass/vegetation generated from landscape data.

Runtime components are **bounded units of storage, rendering, visibility, LOD and collision**. They are not separate independent editable landscapes.

## 4. Foliage placement

- `Engine/Source/Editor/FoliageEdit/Private/FoliageEdMode.cpp`: `FEdModeFoliage::ApplyBrush()` (around 2614), `AddInstancesForBrush()` (around 1562), `RemoveInstancesForBrush()` (around 1622).
- Foliage is managed separately from height sculpting. Tool computes a target instance **density** for a brush area, checks existing instances spatially, samples candidate placement rays, honors landscape-layer filters and foliage type settings, and adds/removes instances to meet the target.
- Render-time foliage instances are grouped by type/mesh; actor-based foliage and mesh-based instancing are separate use cases.

## 5. NorthStar: target architecture (independent C++ design)

```text
Scene V3 / ECS
  LandscapeEntity (world transform, asset reference, selection identity)
    LandscapeComponent (geometry bounds, chunk layout, layer asset, revision)
      TerrainAsset (.nterrain.xml manifest + tiled data as needed)
        BaseHeight (flat / imported / procedural)
        SculptEditLayers[] (non-destructive)
        SurfacePaintLayers[] (YMAT references + splat maps)
        VisibilityMask, Splines, BiomeMasks
        FoliageTypes[] + FoliageInstances by cell
      TerrainRuntimeService
        TerrainProvider -> DirtyChunkScheduler -> RenderGraph mesh residency
                                         \-> Jolt collision recook
                                         \-> navmesh tile invalidation
                                         \-> foliage reprojection
      TerrainEditorMode (Qt)
        Manage | Sculpt | Paint | Foliage
          viewport raycast & preview cursor
          brush stroke transaction + undo/redo
          layer inspector + component selection
```

**Distinct commands to implement** (through the public `engine.world` API, mirrored by Qt):
- `createLandscape({name,origin,size,quadsPerSection,sectionsPerComponent,components,source,material})` -> entity + asset id. Validate complete geometry before changing scene.
- `placeLandscape(id,worldTransform)`, `selectLandscape(id)`, `removeLandscape(id)`.
- `addComponent(id,coord)`, `removeComponent(id,coord)` — avoid destructive component churn on mere LOD changes.
- `beginStroke(id,tool,settings)`, `applyStroke(id,hit)`, `endStroke(id)`, `cancelStroke(id)` — one undo record per drag.
- `setLayerMaterial(id,index,ymatRef)`, `paintLayer(id,index,stroke)`.
- `scatterFoliage(id,type,brush,density)`, `eraseFoliage(...)`.

**Performance and correctness requirements**
1. WorldOrigin-safe double world coordinates; local GPU float positions only after origin conversion. Shared border samples between adjacent components.
2. Refcounted, immutable revisions for jobs; affected component key set derived from brush bounds. Commit revision atomically; cancel obsolete GPU and collision jobs.
3. Do not rebuild the whole resident ring per stroke: update only affected meshes, splat textures, collider heightfield regions and dependent navmesh/foliage cells.
4. Keep physical sampler and visual sampler identical; physics updates happen on the owning simulation thread. Render upload happens through GPU residency/task graph.
5. YMAT material graph provides layer descriptions; a renderer shader must actually consume splat maps. Simply populating `TerrainChunk::surface_weights` does **not** constitute GPU material blending.
6. Foliage stores mesh/prefab type independently from instance data; batch by asset and world cell with GPU instancing, LOD, frustum and occlusion culling. 2D markers alone do **not** constitute foliage rendering.
7. Provide staged error reports instead of crashing for missing/malformed terrain assets; transactional persistence and safe last-known-good revision.
8. Each landscape actor owns a finite configurable area. World Partition streams constituent cells independently. Infinite procedural land is an optional separate world generator mode.

## 6. Gap analysis at time of review

| Feature | Existing NorthStar | Next required |
|---|---|---|
| Procedural heightfield, chunk LOD, Jolt mesh | Implemented | Additional per-landscape identity and transform |
| Terrain XML document + sculpt/paint/foliage data | Implemented | Non-destructive layered composition |
| Qt Terrain Studio + mouse brush | Implemented in source, C++/Qt tests pass | Dedicated Manage creation and component placement in 3D |
| 3D viewport brush hit + terrain geometry preview | Integrated and Qt build passing | Real hardware GPU visual acceptance and brush overlay |
| Terrain source file revision checks | Added to Player code; Player builds | Per-component dirty queues, last-good fallback tests |
| Terrain splat weights | Stored in CPU geometry | Vulkan/D3D12 GPU material layer blending |
| Foliage instances | Stored as XML, 2D map markers | GPU HISM-like batching, placement constraints and collisions |
| Global engine.world JavaScript service | Not yet implemented | Typed service with permissions and undo semantics |

## 7. Recommended acceptance gate

1. Create a finite landscape entity from Manage, save Scene V3, reopen, verify placement and component count.
2. Paint/sculpt across a component boundary: seam error below epsilon, render and Jolt heights agree at contacts.
3. Undo/Redo a full dragging stroke as **one** command; cancel preserves the previous revision.
4. Modify one component: GPU mesh/splat dirty set and Jolt recook set contain only affected components + necessary neighbor borders.
5. Paint 4 YMAT layers; capture and compare actual Vulkan/D3D12 GPU output, verify normal blending/texture scale.
6. Place 10k+ foliage instances with deterministic seed; GPU instance counts, culling and p95 frame time measured.
7. Stream through a multi-kilometer test map: no missing collision, mesh/resource leaks or visual discontinuities.
8. Runtime receives a malformed XML or partially written file: logs warning, preserves valid world and reloads after a valid save.

Reference URLs (read-only):
- https://github.com/Mccrae123/Unreal-Engine-5.3.2/tree/release/Engine/Source/Editor/LandscapeEditor/Private
- https://github.com/Mccrae123/Unreal-Engine-5.3.2/tree/release/Engine/Source/Runtime/Landscape/Private
- https://github.com/Mccrae123/Unreal-Engine-5.3.2/tree/release/Engine/Source/Editor/FoliageEdit/Private
- https://dev.epicgames.com/documentation/unreal-engine/landscape-technical-guide-in-unreal-engine
- https://dev.epicgames.com/documentation/en-us/unreal-engine/landscape-paint-mode-in-unreal-engine
- https://dev.epicgames.com/documentation/en-us/unreal-engine/foliage-mode-in-unreal-engine
