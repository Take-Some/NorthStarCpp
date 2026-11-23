# NorthStar Material Editor vs Unreal Engine 5.3.2
Date: 2026-11-22

Reference: https://github.com/Mccrae123/Unreal-Engine-5.3.2
Inspected: release/Engine/Source/Editor/MaterialEditor/Private/MaterialEditor.cpp

## Reference comparison
UE's original Material Editor creates Viewport, Details, Palette,
Find Results, Preview Scene Settings and Parameter Defaults tabs.
Graph authoring uses SGraphEditor and material-expression nodes.
The implementation below is native NorthStar Qt/C++ with YMAT,
not a copy of Epic's proprietary Slate/Unreal code.

## Changes implemented
- Qt Find Results panel with a typed search across expression name, ID,
  source node operation, parameter, texture slot and material function.
  Selecting a result selects and centers the live QGraphicsItem.
- Palette drag and drop into graph with a whitelisted custom MIME.
- Existing quick-add and Undo/Redo remain authoritative.
- Thirteen typed compiler-supported operations added:
  subtract, divide, min, max, power, clamp, abs, floor, ceil,
  frac, sine, cosine and sqrt.
- Compiler width propagation, HLSL emission and isolated node-preview
  dependency tracing expanded to the same operations.
- Vulkan GLSL token transform supports HLSL frac -> GLSL fract.
- Main and Preview/Details splitter proportions saved to QSettings.
- Transactional Apply writes an updated YMAT, reloads its revision,
  refreshes browser and render cache, and leaves the editor open.
- Material Graph errors now select the real graph tab.

## Tests
- Qt Material Graph Workflow: quick add, duplication, pan,
  cross-node Find Results, Palette drag/drop, invalid diagnostic,
  generated HLSL and all thirteen new operators.
- Editor Material Graph Smoke: isolated GPU preview, PASS.
- Material Function GPU Smoke: actual D3D12 Windows GPU, PASS.
- Material Function GPU Smoke: actual Vulkan Windows GPU, PASS.
- Included GPU material tests use a compound graph with new
  subtract/power/frac/sine/clamp nodes and verify successful rendering.
- Offscreen Qt is insufficient to initialize a GPU preview: run Windows Qt.
- Full Qt Editor build: PASS.

## Non-parity / open work
This is NOT full Unreal Engine 5.3.2 compatibility or pixel-identical UI.
Still open: complete UE expression catalog and material function graph
interfaces, Material Attributes and Static Switches, advanced shader
complexity reporting, all shading/blend models, editor-wide dock/tab
manager, true graph collapsing, comprehensive UE Material Layers, and
a side-by-side screenshot/pixel-diff visual acceptance.
No Unreal Engine C++ source or Slate code was copied into NorthStar.
No Git commit or push was made, and unrelated changes were preserved.

## Reproduce in PowerShell
cd C:\Users\Kayla\Documents\NorthStar\NorthStarCpp
cmake --build out/build --target northstarcpp_qt_material_graph_workflow_smoke northstarcpp_editor_qt --parallel 6
$env:QT_QPA_PLATFORM='offscreen'
.\out\build\northstarcpp_qt_material_graph_workflow_smoke.exe
$env:QT_QPA_PLATFORM='windows'
$env:NORTHSTARCPP_RENDER_PROVIDER='d3d12'
.\out\build\northstarcpp_editor_qt.exe --material-function-smoke
$env:NORTHSTARCPP_RENDER_PROVIDER='vulkan'
.\out\build\northstarcpp_editor_qt.exe --material-function-smoke
