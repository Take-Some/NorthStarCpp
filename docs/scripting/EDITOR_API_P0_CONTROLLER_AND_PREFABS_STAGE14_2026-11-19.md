# NorthStarCpp — Editor JavaScript API P0, Stage 14
Date: 2026-11-19
Status: local source changes; production Editor/Player not deployed.

## Editor-owned extension controller
Added `qt_editor_extension_controller.hpp` defining `QtEditorExtensionController` and its separate V8 worker, project VFS, watcher, reload timer, approval scope and event dispatcher. `QtEditorWindow` owns this controller independently of the Script Console; the Console delegates mod lifecycle/events and retains only its interactive REPL worker. Editor View menu has explicit Load Project Extensions (read-only) and Unload Project Extensions actions, usable with the console hidden. Atomic generation token rejects stale queued operations following scope/project change; permission changes during reload revoke the previous context.

The controller's method implementations and manifest/binder helper functions currently remain in `qt_editor_script_console.cpp` although its object/thread ownership is independent of the console. Separate translation units for those helpers remain a source-structure cleanup.

## Scene V3 transactional creation
Added native-only `EditorCommandKind::instantiate_prefab`, `create_character` and `create_player_blueprint`. Calls reuse `editor_tools::instantiate_prefab`, `player_character::add_character_components` and `player_blueprint::create`. `EditorCommandReceipt::created_entity_id` lets the editor resolve the correct newly created Pawn or actor. `QtEditorWindow::instantiatePrefab` and `placeActorById` now submit these commands for Scene V3, retaining V1/V2 legacy fallbacks. Scripts cannot submit native payloads. Existing command batches retain revision checks, validation, atomic rollback and one Undo checkpoint.

## Verified
- Qt C++ syntax/type checks for `qt_editor_script_console.cpp`, `qt_editor_window_commands.cpp`, `qt_editor_window.cpp`: PASS.
- Engine API CTest suite: 8/8 PASS.
- `git diff --check` of affected tracked sources: PASS.

## Remaining
No full production Qt Editor/Player link or deployed binary; no GUI-level validation of hot reload, prefab insertion and undo under running Editor. Material Graph XML `.ymat` authoring API, typed `.nvehicle` authoring, mod dependencies/enablement/audit, gameplay-only Player Mod Host and D3D12/Vulkan performance QA are not completed. Some specialized Gizmo and editor mutations still require audit. No commit or push; unrelated workspace changes preserved.
