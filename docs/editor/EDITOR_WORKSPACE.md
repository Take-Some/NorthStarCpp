# NorthStarCpp — Qt Editor Workspace

Updated: 2026-11-20. This is the **current Qt 6 Editor** workflow, not the retired Win32-editor migration plan. For feature-by-feature acceptance and missing behavior consult [Capability Registry](../CAPABILITIES.md) and [Current Status](../CURRENT_STATUS.md).

## Application and ownership

The active authoring executable is `northstarcpp_editor_qt.exe`, with entry point `engine/northstarcpp/modules/editor/qt_editor_main.cpp`. Its window is implemented across `qt_editor_window*.cpp`. Qt's `QMainWindow` hosts a GPU-backed viewport, World Outliner, Details/Inspector, and the **docked Content Browser**. The Content Browser is also buildable as a separate Qt application, but it is **not** a second scene editor.

The project scene, ECS/world adapters and editor command services own state. Widgets present and submit edits through the shared services; they must not establish a second authoritative scene or physics implementation. Native render, physics and asset operations remain in C++ provider/host interfaces rather than being reimplemented by Qt controls.

## Normal authoring workflow

1. Launch via `.\\northstarcpp.cmd editor` after configuring and building, or open a project through the Qt Project Manager.
2. Open a project's `.nscn` scene and its project `assets/` root. Engine-owned `sharedAssets` are available through the layered asset/VFS contract.
3. Select an entity in the World Outliner or viewport, inspect/edit its components in Details, and manipulate its transform through viewport gizmos.
4. Open the **docked Content Browser** to browse, search, preview and edit project resources. See [Qt Content Browser](QT_CONTENT_BROWSER.md). Multiple Content Browser docks/tabs are supported in the current Qt source.
5. Use editor Play/Stop and the common Undo/Redo command path for supported operations. Do not assume every nested asset operation is covered by Undo until its specific test passes.

The current player/possess model is controller → Pawn → CharacterMotor / mesh-animation / camera rig, not the old `SceneObject::player` flag. Consult [Gameplay acceptance](../gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md).

## Source-backed editor areas

| Area | Maintained implementation |
| --- | --- |
| Qt window and docks | `engine/northstarcpp/modules/editor/qt_editor_window*.cpp` |
| Editor bootstrap and smoke modes | `engine/northstarcpp/modules/editor/qt_editor_main.cpp` |
| Content Browser widget/catalog | `engine/northstarcpp/modules/editor/qt_content_browser.cpp`, `asset_catalog.cpp` |
| Viewport and gizmos | `engine/northstarcpp/modules/editor/qt_editor_viewport.cpp`, `qt_editor_gizmo.cpp` |
| Outliner, inspector and transactions | `qt_editor_window_outliner.cpp`, `qt_editor_window_inspector_workspace.cpp`, `qt_editor_window_commands.cpp` |
| Scene-facing services | `qt_editor_scene_api.cpp`, public editor command/data API headers |

All paths in the table are relative to the module directory unless a full path is shown. A compiled UI or a registered smoke test is **not** equivalent to acceptance of the complete interaction on the current source tree.

## Verification and limits

Use `.\\northstarcpp.cmd test` for the configured build. For focused Qt content and GUI regressions, inspect `qt_editor_main.cpp` smoke options and the registered CTest targets, and report the exact build directory and result. The existing test code includes dock presence, multi-browser, and two-Pawn/Undo scenarios; this document does **not** assert a successful current-run PASS.

Production sign-off still requires manual editor/PIE workflows, stable GPU render/capture, clean release packaging and independent-install validation. Old Win32 menus (`View > Open Native Content Browser`, `Legacy Asset Panel`) and historical `out/*-20261114` build directories are **not** valid instructions for the active Qt Editor.
