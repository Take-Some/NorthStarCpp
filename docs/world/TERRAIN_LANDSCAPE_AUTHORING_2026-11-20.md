# NorthStar Terrain & Landscape Authoring — 2026-11-20

## Scope

This milestone extends the existing provider-neutral procedural terrain pipeline
rather than replacing it with a second ground/physics model.

- Native world-space brush document: `TerrainEditDocument`
- Native `.nterrain.xml` editable asset, derived from the same `TerrainConfig`
  seed, chunk width and LOD0 grid spacing as the runtime
- Terrain brush modes: Raise / Lower / Flatten / Smooth / Noise
- Four-component normalized paint/splat weights and YMAT references
- Foliage placement/erasure with deterministic per-instance IDs and
  four prefab reference slots (stored, **not** yet GPU-instanced)
- XML serialization and strict asset/ref/coordinate validation
- Qt **Tools → Terrain & Landscape Studio...** with interactive 2D terrain
  map, brush controls, material/foliage refs, 32-step local Undo/Redo
  and project Save

## How to use the authoring preview

1. Open or save a project Scene V3 in the Qt editor.
2. Select a scene actor for the initial map focus and, if desired, runtime
   `follow_entity`.
3. Open **Tools → Terrain & Landscape Studio...**.
4. Choose Raise/Lower/Flatten/Smooth/Noise or Paint Material, set the brush
   radius and strength, and paint using left-click/drag on the **2D** map.
   For Paint, select slot 0–3 and specify its existing `.ymat` material.
   For foliage, set a prefab reference in the slot and choose
   Scatter Foliage / Erase Foliage.
5. Click **Save** to create
   `assets/streaming/landscape.nterrain.xml` and update
   `assets/streaming/procedural_terrain.json`.

The saved JSON gains `edit_asset`, e.g.:

```json
{
  "enabled": true,
  "follow_entity": "TestPawn",
  "edit_asset": "assets/streaming/landscape.nterrain.xml"
}
```

This is only an **excerpt** of the project configuration, not a complete
required manifest. Runtime terrain is enabled only when a non-empty follow
entity is set. Choose an actor that actually exists in the active scene.

## Runtime integration

- `TerrainProvider::height()` samples the procedural height plus the
  bilinearly sampled, world-anchored sparse edit delta.
- Visual LOD meshes and fixed-resolution collision meshes use the same
  height sampler, preventing an independent physics heightfield.
- Each visual vertex receives a CPU `surface_weights[4]` entry ready for
  future provider-neutral material blending.
- The authored terrain document is loaded through
  `assets/streaming/procedural_terrain.json`, then shared immutably with
  `TerrainStreamer`, `TerrainAsyncStreamer` and the Jolt physics bridge.
- Editing is authored and saved separately; a running scene does not
  receive automatic per-stroke hot updates. Restart/reload the project
  session to load a newly saved document.

### Production limitations, not yet implemented

1. 3D brush input, raycast hit testing and visible brush cursor directly
   inside the D3D12/Vulkan Qt viewport. The current Studio is a **2D map**.
2. GPU-driven four-way splat blending shaders, texture sampler binding,
   triplanar mapping, slope/height material rules and full YMAT integration.
   `surface_weights` are CPU data today.
3. GPU-instanced vegetation rendering, wind, culling, LOD/HLOD,
   density masks, tree collisions and biome scattering. Foliage items
   are currently stored and visualized as 2D editor markers only.
4. Integrating terrain document Undo/Redo into the global editor
   transaction service and public `engine.*` JavaScript service.
5. Selective dirty-chunk invalidation and async recook after an edit,
   cross-sector work queues, transactional file saving and asset dependency
   tracking. Reopening a scene is required to load saved changes.
6. Heightmap import/export, erosion, stamps, holes, road/spline carving,
   texture masks and full map-sized World Partition QA.
7. Actual visual acceptance under D3D12/Vulkan, shader GPU readback,
   performance measurements and full build/regression coverage.

## Verified checks

- `northstarcpp_terrain_authoring_smoke.exe`: PASS. Confirms sculpt,
  paint weights, XML roundtrip, foliage, LOD edge agreement,
  visual/physics height parity and async startup.
- `northstarcpp_qt_terrain_studio_smoke.exe`: PASS in Qt offscreen
  mode. Confirms opening the dialog, mouse-driven sculpting and
  creation of a valid runtime JSON + XML asset.
- C++ compiler syntax-only checks passed on
  `qt_terrain_studio.cpp`, `qt_editor_window_setup.cpp`,
  `terrain_authoring.cpp`, `world_foundation.cpp`.
- `northstarcpp_editor_qt` target rebuilt successfully in the
  existing `out/build` tree on retry. This is **not** evidence of
  GPU rendering acceptance.

No broad cleanup, commit/push, asset migration or production dist
replacement was performed. The working tree already had unrelated
in-progress changes before terrain implementation.
