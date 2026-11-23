# NorthStar Sculpt: no height changes — root-cause fix (2026-11-20)

## Symptoms

The 3D Landscape viewport accepted mouse input, but Sculpt Raise/Lower changed neither the visible terrain nor the XML height samples. Some projects showed no terrain surface if their YMAT reference was blank.

## Reproduced causes and fixes

1. **Unsigned origin overflow in finite Landscape clipping.** In `TerrainEditDocument::apply()`, expression `-config_.components_x * width * 0.5` negated an unsigned integer before conversion. For a 2x2 Landscape this produced a huge positive lower bound and rejected every Sculpt sample. Fixed by converting to `double` before negation. Added an explicit **positive Sculpt test** on finite geometry and a test comparing a raised Jolt collision vertex against the pre-edit collider.
2. **Orbit camera intercepted LMB.** `QtEditorViewport::mousePressEvent` / `mouseReleaseEvent` handled all orbit LMB clicks before Terrain Studio's brush callbacks. Landscape's active brush and placement now own LMB; orbit camera keeps RMB navigation. Qt offscreen test simulates an LMB stroke with Orbit Mode enabled and validates press/stamp/release.
3. **Terrain preview restarted every stamp.** `TerrainStudioDialog::refresh()` recreated the TerrainStreamer and cleared the GPU chunk map. Added stable, immutable revision snapshots, `changed_from()` and `replace_edits()` so only overlapping resident chunks are regenerated. This preserves GPU preview residency while Sculpt moves.
4. **Missing YMAT suppressed the entire mesh.** Qt Studio now publishes the Terrain preview even for empty material strings, and the common `Viewport::draw` terrain pass emits neutral untextured triangles when the native triangle API exists. The fallback respects the bounded triangle budget; assigning YMAT remains recommended for large terrains.
5. **No visual indication when brush missed surface.** The Qt dock now has `Focus Landscape` and receives a clear no-hit message. Ray/heightfield intersection supports entry from either side of the surface.

## Evidence

```powershell
cmake --build out/build --target northstarcpp_editor_qt northstarcpp_player --parallel 3
ctest --test-dir out/build -R 'northstarcpp_(world_foundation|terrain_authoring|qt_terrain_studio)$' --output-on-failure
```

All three target tests pass; Qt Editor and Player compile and link successfully. The Qt regression asserts an empty-material preview's terrain height actually changes after applying Sculpt, in addition to the core test checking raised generated collision vertices.

## Operator verification

1. Quit the old Qt Editor process. Launch `out/build/northstarcpp_editor_qt.exe`.
2. Load your Scene V3 and select the Landscape entity.
3. Open **Landscape Mode (Shift+2)**, select Sculpt → Sculpt Raise, choose Radius 15–30m, Strength 2–5m, and default Circle / Smooth profile.
4. Click **Focus Landscape** to place the camera above the current terrain. Move the cursor over the visible terrain and LMB-drag; the revision count and height geometry should change. A no-hit message identifies when the ray misses.
5. Click **Save** in the Landscape dock to persist `.nterrain.xml`; save the Scene separately with Ctrl+S.

## Limitations

These are compile/CPU/offscreen Qt test results, not live GPU pixel-readback QA on the user's display. The fallback is an untextured debug surface if YMAT is absent, not a replacement for YMAT materials; large-area debug triangles have a bounded GPU submission budget. Commits/push and production `dist` were not performed.
