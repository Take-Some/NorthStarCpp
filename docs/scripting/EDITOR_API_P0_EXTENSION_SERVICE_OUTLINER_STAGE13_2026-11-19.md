# NorthStarCpp Editor API — P0 Extension Service and structural commands (Stage 13)

Date: 2026-11-19
Scope: incremental production-source changes; no production Editor/Player replacement.

## Implemented

### Engine ProjectService
- New public `northstarcpp/script_extension_service.hpp` owns project-scoped VFS reads, isolated extension Host, reload/reconciliation and privilege revocation.
- `mount(project,policy,AssetStore)` refreshes VFS provider without replacing healthy V8 contexts when the scope is unchanged. Project/policy changes revoke all previous contexts.
- Supports pluggable `Host::ReadSource` for non-Qt integration and headless tests.
- Prevalidates manifests (including duplicate IDs and size limits); malformed index fails closed, syntax failure for an unchanged scope preserves existing context; changed grants are revoked by Host before replacement.
- `QtEditorScriptConsole` now owns a UI/worker-side `ProjectService` client rather than owning `Host` and VFS lease logic directly.
- Remaining independence gap: Script Console still owns the Qt worker thread, permission widgets, index parser, filesystem watcher and load buttons. Move their orchestration to an Editor-owned extension controller in the next iteration so mods can run without opening the console.

### Atomic Editor Commands
- Added native-only `create_actor`, `duplicate_actor`, `delete_actor` and `replace_component`.
- Added `set_parent` and `set_layer` with stable ID validation, parent existence/cycle validation and existing-layer validation.
- V3 Outliner drag/reparent, move-to-layer, multi-duplicate, subtree delete and simple asset creation now use the same `IEditorCommandsApi` transaction path.
- V3 Place Actors camera/light/component and procedural geometry placement use a two-command atomic create-and-attach batch.
- V3 Details raw component replacement uses native `replace_component`, requiring same owner/type/version and a provider-valid payload. Typed field changes and batch edits were already command-based.
- Legacy V1/V2 authoring fallback remains intact. Specialized player-blueprint/prefab creation and other advanced editor mutation routes have not all migrated.
- Scene selection is re-resolved against stable actor IDs after structural commands so an erased actor's old array index cannot silently select another actor.

### Script restrictions
- Grant-scoped `engine.editor.commands.execute()` now supports `{type:"parent",parentId:"..."}` and `{type:"layer",layer:"..."}` on the **single explicitly approved entity ID**.
- Script caller must supply a nonzero observed revision; invalid/unknown parents and cyclic moves are rejected in native authoring.
- Scripts cannot submit native-only creation, deletion, duplication or opaque component replacement. Permission checks remain exact per actor and component field.
- Generated TypeScript contract and schema description updated.

## Verified
- Targeted C++ `-fsyntax-only` against configured Qt build for four affected TUs: `qt_editor_window.cpp`, `qt_editor_window_commands.cpp`, `qt_editor_window_outliner.cpp`, `qt_editor_script_console.cpp`: passed.
- `script_extension_host_smoke`: passed, including new engine ProjectService mount/scope/reconcile/revoke tests using mock VFS.
- `ctest --test-dir tests/engine_api_registry/.build-ninja --output-on-failure`: **8/8 passed**.
- `tools/dev/generate_engine_api_script_contracts.py --check`: passed.
- `git diff --check` on affected tracked sources: passed.

## Blockers and remaining scope
- Production Qt Editor linking was NOT performed: `out/build/AssetManager.dll` was locked by a running process (Permission denied). Targeted syntax checks avoid replacing active binaries.
- No in-editor GUI/GPU acceptance run for Outliner/Details, nor Player/D3D12/Vulkan performance tests with active mods.
- Engine ProjectService exists, but its owning thread and UI load triggers still originate in Script Console; full UI-independent extension controller remains P0 work.
- Structural EditorCommand batches are native-only for create/delete/duplicate; safe, separately approved JS permissions would be needed before exposing such mutations to mods.
- Specialized prefab/player creation, advanced Details property routes and Gizmo finalization may still rely on legacy scene mutation paths; audit each before claiming full Editor API parity.
- Material Graph public XML `.ymat` versioned editing and Vehicle Rig typed `.nvehicle` mutations remain P1.
- Mod dependency resolution, enablement and permission audit remain P1.
- Player's separate gameplay-scoped Mod Host remains P2.
- Existing unrelated working-tree changes were preserved. No commit, push or production deployment performed.
