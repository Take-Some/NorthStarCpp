# NorthStarCpp — Qt Editor Workspace

Updated: 2026-11-28. This is the **current Qt 6 Editor** workflow, not the retired Win32-editor migration plan. For feature-by-feature acceptance and missing behavior consult [Capability Registry](../CAPABILITIES.md) and [Current Status](../CURRENT_STATUS.md).

## Application and ownership

The active authoring executable is `northstarcpp_editor_qt.exe`, with entry point `engine/northstarcpp/modules/editor/qt_editor_main.cpp`. Its window is implemented across `qt_editor_window*.cpp`. Qt's `QMainWindow` hosts a GPU-backed viewport, World Outliner, Details/Inspector, and the **docked Content Browser**. The Content Browser is also buildable as a separate Qt application, but it is **not** a second scene editor.

The project scene, ECS/world adapters and editor command services own state. Widgets present and submit edits through the shared services; they must not establish a second authoritative scene or physics implementation. Native render, physics and asset operations remain in C++ provider/host interfaces rather than being reimplemented by Qt controls.

## Normal authoring workflow

1. Launch via `.\northstarcpp.cmd editor` after configuring and building, or open a project through the Qt Project Manager.
2. Open a project's `.nscn` scene and its project `assets/` root. Engine-owned `sharedAssets` are available through the layered asset/VFS contract.
3. Select an entity in the World Outliner or viewport, inspect/edit its components in Details, and manipulate its transform through viewport gizmos.
4. Open the **docked Content Browser** to browse, search, preview and edit project resources. See [Qt Content Browser](QT_CONTENT_BROWSER.md). Multiple Content Browser docks/tabs are supported in the current Qt source.
5. Use editor Play/Stop and the common Undo/Redo command path for supported operations. Do not assume every nested asset operation is covered by Undo until its specific test passes.

The current player/possess model is controller → Pawn → CharacterMotor / mesh-animation / camera rig, not the old `SceneObject::player` flag. Consult [Gameplay acceptance](../gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md).

## Finding a command or shortcut

Open **Edit > Find Command** (default **Ctrl+Shift+P**) or choose **Find** on the toolbar. Search words can come from the command name, menu path, shortcut, or action ID, in any order. For example, `layouts asset` finds **Asset Editing** under **Window > Editor Layouts**. Use the arrow keys to choose a result and Enter to run it.

Open **Tools > Keyboard Shortcuts** to use the same search on configurable commands. Select a row, enter a binding, choose **Assign**, then **Save**. **Cancel** discards pending edits.

## Restoring a workspace layout

Use **Window > Editor Layouts** for the Level Editing and Asset Editing layouts, named saved layouts, and Previous Layout. Saved layouts include additional Content Browser tabs. The editor validates saved Qt layout data before applying it; a corrupt layout is rejected without leaving immersive mode or replacing the active panels or Previous Layout entry.

## Viewport preview controls

Open **View > Game View** or press **G** while the viewport has focus to hide the grid, transform handles, selection outlines, collision guides, unbound character markers and terrain editing overlays. Game View preserves each **Show** setting; changing one while the guides are hidden takes effect when Game View is switched off. Hidden handles cannot transform actors, and entering Game View completes an active editing gesture. Actor selection and camera navigation remain available.

Open **View > Realtime** or press **Ctrl+R** while the viewport has focus to continuously update the native GPU preview and its skeletal animation. Realtime is off by default and its preference is saved with the workspace. When it is off, edits, camera movement, shader reload completion and selection changes still refresh the preview. Realtime does not start Play In Editor or gameplay simulation. Both actions are also available under the viewport **Options** menu and in command search; Game View is additionally available in **Show**. These shortcuts do not activate while typing in another panel.

These controls follow the interaction conventions in [Epic's Unreal Engine 5.3 viewport documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/viewport-controls-in-unreal-engine?application_version=5.3), using NorthStar's existing Qt actions and native renderer. The selected NorthStar draw mode is retained when Game View changes.

## Moving actors in the World Outliner

Select several actors and drag them onto another actor or layer to move them together. Selected descendants stay attached to their selected ancestors. A successful drag is one editor transaction, so one **Undo** restores the whole move and **Redo** reapplies it. A drop onto the selection itself or one of its descendants is rejected. If the scene changes before a queued drop is applied, the editor rejects the outdated request and explains that the actors should be dragged again.

The move planner uses stable entity IDs for Scene V3, validates the complete request before applying it, and submits one batch through the existing editor command service. New Scene and Open Scene invalidate requests from the previous scene.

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
