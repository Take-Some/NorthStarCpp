# NorthStar Material Editor — UE 5.3.2 comparison, 2026-11-23

**Status:** verified incremental functional improvements, NOT full Unreal parity.

Original reference: https://github.com/Mccrae123/Unreal-Engine-5.3.2.git
Inspected UE MaterialEditor/Private: MaterialEditorTabs.cpp, SMaterialPalette.cpp,
SMaterialEditorViewport.cpp, SMaterialEditorStatsWidget.cpp,
MaterialEditorActions.cpp. Implementations are independently written Qt/C++;
UE code is covered by Epic EULA and cannot be transplanted into
GPL-licensed NorthStar without appropriate permissions.

## Delivered
- Texture Sample expression cards display real project VFS texture pixels,
  including supported YTD, using the existing bounded thumbnail decoder;
  thumbnail cache is invalidated on material texture binding changes.
  Texture previews do not mutate graph JSON or shaders.
- Node creation uses held expression shortcut + click on empty canvas,
  instead of accidental insertion on a plain key press.
  Supported subset: 1-4, A, D, E, F, L, M, N, O, S, T, V.
  Space/Tab opens searchable expression menu.
- Dragging a pin onto empty graph opens the same searchable menu.
  The newly spawned expression is auto-wired using the existing type
  compatibility and cycle detection, with stable pin re-resolution.

## QA
- GCC compiled Qt graph editor and Qt Material Editor host.
- Graph workflow tests passed, including new texture thumbnail and
  keyboard/mouse auto-wiring regressions.
- Typed SSA, real HLSL, Material Graph authoring: selected tests passed.
- Material GPU smoke passed on D3D12 and Vulkan.
- GPU images matched prior per-backend PNG SHA-256 reference captures.
- Git diff --check: no errors.
- Built a separate QA executable to avoid overwriting an active Editor:
  out/build/northstarcpp_material_editor_ue_qa.exe
- Screenshot artifacts: out/qa/material_ue_parity_20261123/

## Still needed for full parity
1. UE's full Material Expression catalogue and typed IR/shader backend parity.
2. Multi-output Texture Sample component pins and complete Material Attributes.
3. Per-expression live GPU preview (presently only selected-node GPU
   preview plus real bound-texture and literal node thumbnails).
4. Full Material Layers / Functions / Static Switch authoring and semantics.
5. Platform-specific GPU statistics, shader instruction cost and exact errors.
6. Identical Slate-style dock/tabs, resize, DPI behavior and pixel-by-pixel
   GUI acceptance against UE5.3.2 running at a matched resolution.
7. Full KaylaNightCity and clean production QA; existing shared YMAT identity /
   NSP asset pipeline block remains independent.

No UE code copied, no commit/push and no live executable overwritten.
