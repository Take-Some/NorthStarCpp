# NorthStar Material Editor — Unreal Engine 5.3.2 functional reference

Date: 2026-11-22. Scope: **native NorthStarCpp/Qt implementation**, GNU GCC/C++17.
Source reference: https://github.com/Mccrae123/Unreal-Engine-5.3.2
Feature-reference documentation: https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-material-editor-ui
Licence: the linked repository uses Unreal Engine EULA; **no Epic source code or
assets were copied into NorthStar**. Exact deep `Engine/Source/Editor/MaterialEditor`
files were not accessible in the browser during this audit. Only the root
tree, EULA, public documented UI behavior, and NorthStar code were inspected.

## What exists in NorthStar before this iteration

- Engine-owned YMAT, surface parameters and material layers; compiler-owned
  Material Graph JSON and HLSL expression generation.
- Typed inputs, graph edges/cycle detection, live editable properties,
  Material Functions, copy/paste, comment groups, snap-to-grid, Undo/Redo,
  fit/focus, categorized expression library, 3D material preview and
  graph compilation validation.
- YMAT persistence and asset-level material authoring already integrated
  into Asset Browser and Editor.

## Implemented in this iteration

| Reference workflow | Native NorthStar feature | Files |
|---|---|---|
| Graph navigation | Right-drag / middle-drag pan; preserve stationary RMB context menu | qt_material_graph_editor.cpp |
| Connection ergonomics | Alt+left-click on input breaks a connection | qt_material_graph_editor.cpp |
| Expression creation | Tab popup with categories, live filter, keyboard Return; A/M/L/T/S/V/1–4 shortcuts | qt_material_graph_editor.cpp |
| Duplicate selection | Ctrl+D, stable fresh IDs, offset, internal edge remap; external edges detached, compiler 64-node and 32 KiB caps enforced | qt_material_graph_editor.cpp/.hpp |
| Node palette | Human-readable expression names | qt_material_graph_editor.cpp |
| Workspace polish | Two rows: core actions and expression editing; consistent dark controls and inspector layout | qt_material_graph_editor.cpp |
| Shader inspection | Read-only HLSL expression definitions emitted by NorthStar compiler with copy action, explicit error display | qt_material_graph_editor.cpp/.hpp |
| QA | Real Qt graph interaction, search popup, native shortcuts, duplicate edge remapping, Alt disconnect, RMB pan, compiler HLSL source | tests/qt_material_graph_workflow_smoke.cpp, CMakeLists.txt |

**Important:** generated HLSL definitions are not a fully linked GPU shader.
Material Functions are expanded through the engine compiler, not by
executing external shader code. The existing GPU preview pipeline was
left intact.

## Validated gates

- GNU GCC build: `northstarcpp_editor_qt`, `northstarcpp_qt_material_graph_workflow_smoke` PASS.
- `northstarcpp_qt_material_graph_authoring` PASS.
- `northstarcpp_qt_material_graph_workflow` PASS (including popup search, typed source generation, pointer interactions and graph duplication).
- `northstarcpp_qt_material_function_gpu` PASS after building missing QA binary.
- `northstarcpp_material_graph_typed` PASS.
- `northstarcpp_material_graph_hlsl` PASS.
- `git diff --check` PASS for touched tracked files.
- `northstarcpp_material_functions` **BLOCKED BY FIXTURE**: test references
  `MaterialFunctions/SoftTint.material-function.json` in the old
  NorthStarFirstPersonPlatform project, no longer present. Do not interpret
  that as a material compiler regression or recreate user project data.

## Production parity still OPEN

1. **P0 — Runtime/compiler parity:** unify the 64-node / 32 KiB limits
   across Material Graph, Material Functions, saving and cooked assets;
   profile a safe larger limit with graph DAG and shader compiler guards.
2. **P0 — Correct surface model:** support the full required PBR output
   contract (especially graph-driven normal/AO/specular extensions) through
   CPU compiler, HLSL GLSL, D3D12/Vulkan GBuffer and GPU preview, rather
   than exposing disconnected UI pins.
3. **P1 — Real-time previews:** incremental and cancelable shader compiles,
   texture sample thumbnails and node subgraph previews; explicit live
   update policy with CPU/GPU budget and failed-shader fallback.
4. **P1 — Node authoring:** drag from palette onto graph, wire insertion,
   reroute nodes, material parameter collections, multi-select alignment
   and graph-local search results/panning to matches.
5. **P1 — Diagnostics:** in-graph compile error markers, shader assembly
   and driver diagnostics, instruction/descriptor/texture fetch counts from
   actual graphics backends (not estimated text-only statistics).
6. **P2 — Authoring workspace:** dockable preview/details/palette/stats,
   configurable workspace persistence, Material Instance hierarchy, and
   high-resolution multilayer mask debugging.
7. **P2 — QA:** compare D3D12 and Vulkan output on real test assets with
   screenshot/diff and measured GPU timing, then run YMAT save/reload/cook
   cycle and project-level end-to-end validation.

Until these are completed, **feature parity with Unreal Material Editor is
not claimed**. This is a tested first UX/workflow modernization increment.
No commit, push, release distribution replacement or Unreal source copy.
