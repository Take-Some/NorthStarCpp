# NorthStar Landscape Brush Parity (UE 5.3.2, 2026-11-20)

**Reference inspected read-only:** https://github.com/Mccrae123/Unreal-Engine-5.3.2.git, branch `release`. No Epic proprietary source, shaders or assets copied.

## Verified source locations
- `Engine/Source/Editor/LandscapeEditor/Private/LandscapeEdMode.cpp`, lines ~239–300: Manage/Sculpt/Paint tools, Erosion, HydraErosion, Ramp, Noise, Flatten and Retopologize initialization.
- `LandscapeEdModeBrushes.cpp`, ~175–185 and ~951–1076: independent radius/falloff and Circle Linear/Smooth/Spherical/Tip profiles; ~1082–1129 Alpha and Pattern brushes.
- `LandscapeEdModePaintTools.cpp`, ~443: Sculpt; ~705: Smooth including kernel/pressure; ~856: Flatten (target and sampled modes); ~1277: Noise.
- `LandscapeEditorDetailCustomization_NewLandscape.cpp`, ~1283–1295: component and resolution clamping.

## Implemented independently in NorthStar
- `TerrainBrush` supports configurable 0–100% feather ring, Linear/Smooth/Spherical/Tip falloff, Circle/Alpha/Pattern shapes, grayscale bilinear texture masks with rotated alpha stamps and world-space tiled patterns.
- Pen pressure multiplier, actual `QTabletEvent` press/move/release handling, strict bounded input validation, explicit minimum/maximum composed heights and atomic invalid-stamp rejection.
- Finite landscape footprint/disabled component clipping with shared seam samples.
- Sculpt Raise/Lower/Flatten/Smooth/Noise, Erase, two-click Ramp, and **approximations** of thermal and hydraulic erosion (not a full simulation of UE Erosion).
- Flatten supports picked surface height or explicit target, Raise Only/Lower Only; smooth kernel radius 1–16 cells.
- Qt Landscape Mode exposes radius, falloff percent, profile, shape, collapsible advanced brush settings including clamp, pressure, grayscale texture, rotation and tiling; avoids expanding the crowded dock.
- Viewport transient geometry draws outer brush outline and the inner constant-strength ring aligned to the authored heightfield; the outlines do not save to Scene V3.
- Existing TerrainEditDocument revisioning/dirty chunk streamer and Jolt bridge remain the single edit/runtime path.

## Acceptance
Build targets: `northstarcpp_editor_qt`, `northstarcpp_player`, `northstarcpp_terrain_authoring_smoke`, `northstarcpp_qt_terrain_studio_smoke`.
CTest: `northstarcpp_world_foundation`, `northstarcpp_terrain_authoring`, `northstarcpp_qt_terrain_studio`.
Extended tests: all four falloff profiles, pressure, clamp and invalid input atomics, Alpha/Pattern, Erase/Ramp/erosion, finite removed-component clipping; Qt compact panel switching and advanced controls.

## Known gaps / do not claim full UE parity
- UE iterative Erosion/HydraErosion, Retopologize, Mirror, holes/Visibility, Spline, Gizmo, region Copy/Paste and non-destructive Edit Layers remain outstanding.
- Brush masks loaded from image files are session-local, not persistent engine VFS assets; no per-project preset library yet.
- Stylus propagation through a native child HWND, and GPU circle placement on live terrain, have not been manually hardware-verified.
- Unreal's exact internal 16-bit height encoding and numeric behavior are not identical to NorthStar's float-meter clamping.
- GPU YMAT blending, foliage instancing, multiple independent Landscape actors, and complete `engine.world` JavaScript API remain outstanding.
- No commit/push or production dist replacement performed.
