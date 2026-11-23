# NorthStarCpp — Stage 16: Composite Scene Commands, Asset Transactions, Player Mod Host

Date: 2026-11-19
Repository: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Scope: local source changes, separate QA executables. No production Editor/Player DLL or installed distribution replaced.

## P0 — Compound Scene V3 authoring commands

- Added native-only `EditorCommandKind::apply_collider_document`, `apply_player_blueprint_document`, `set_size`, `set_asset`.
- The two document commands receive a prepared immutable `Scene V3`, enforce the same entity count and ID order, guard changes to unrelated scene metadata/components and use one existing copy-on-write `applyCommandsViaApi()` commit, revision check, `validate_scene` and scene-history checkpoint.
- Player Blueprint allows the authored Pawn subtree and narrowly accepts cross-Pawn auto-possess startup-flag updates (pawn/controller-specific bytes), but not general unrelated component changes.
- Player Blueprint dialog now submits a composite command; generated Collider mesh/hulls/authoring commit submits one atomic composite command; Collider + basic multi-selection Details edits submit typed commands. Legacy V1/V2 compatibility fallbacks remain.
- Full running GUI acceptance of Pawn switching, Collider generation and Undo remains pending. Existing editor tools may still have specialized authoring routes requiring audit.

## P1 — Public XML asset authoring transactions

New `editor_asset_transactions_api.hpp` defines native editor-scoped `IEditorAssetTransactionsApi`:
- `read(reference)` provides canonical XML text plus full resource SHA-256 revision.
- `replaceYmatXml(reference,xml,expected_revision)` validates NEF8 kind-4 XML and preserves material count, identity and order.
- `setVehicleScalar(reference,section,wheel_index,field,value,expected_revision)` uses typed allowlisted `.nvehicle` edits and post-edit vehicle parser validation.
- `undo(reference,expected_revision)`, `redo(...)` restore file snapshots with revision CAS.
- Source implementation `qt_editor_asset_transactions.cpp/.hpp` restricts project-relative paths, rejects outside-project symlink traversal, checks complete file reads, uses `QLockFile` and atomic `QSaveFile`, bounds resource history to 16 entries.

Registered `engine.editor.assets` through the Qt owner-thread API dispatcher and Editor `EngineApiRegistry`. The service does not grant unrestricted file operations to project scripts.

Material Graph windows:
- Standard project `.ymat` editor saves through public resource API, retaining the revision observed when dialog opened.
- Multi-entry `.ymat@entry` project editor uses the same API and preserves all sibling material entries; shared-assets standalone/legacy fallback still exists.
- `qt_material_library_edit::patch_descriptor_xml` converts the existing typed Material Graph editor descriptor into the authoritative XML YMAT document.

## Common Editor Undo/Redo ordering

`QtEditorWindow` records ordered Scene and asset authoring checkpoints and dispatches Ctrl+Z / Ctrl+Y to the corresponding Scene or Asset transaction service. Asset commits notify the Editor through a callback; branch/history depth is bounded to 16 operations. History resets when switching scenes. File Undo refreshes Content Browser/material/viewport caches.

This is an initial in-session common timeline; full GUI interleaving tests, external file change conflicts, and cross-editor process coordination still need acceptance. Asset history is not durable across restarts.

## P2 — Separate Player JavaScript host foundation

New header-only `northstarcpp/player_mod_host.hpp` supplies `player_mods::PlayerModHost`:
- Dedicated project VFS and isolated per-mod V8 runtime via `ProjectService`.
- Runtime registry context, **no editor read/write capabilities**, explicit game read/input/entity grants with validation, fail-closed grant changes and project changes.
- Only `northstar.player.*` events permitted through this host.
- Headless extension smoke covers successful Player host launch, event delivery, editor event denial, editor grant rejection/revocation.

The new host is **not yet integrated into the live Player startup/tick/event/shutdown path**. Existing game scripting continues to use its prior bootstrap. No claim of runtime Player Mod integration.

## Build and QA

PASS:
- C++ MinGW `-fsyntax-only`: `qt_editor_window_commands.cpp`, `qt_editor_window_setup.cpp`, `qt_editor_window_workspace_signals.cpp`, `qt_editor_window.cpp`, `qt_editor_scene_api.cpp`, `qt_editor_window_materials.cpp`, `qt_material_asset_dialog.cpp`, `qt_material_library_edit.cpp`, `qt_editor_asset_transactions.cpp`.
- `script_extension_host_smoke` rebuilt, including isolated Player Mod Host permissions.
- `ctest --test-dir tests/engine_api_registry/.build-ninja --output-on-failure`: **8/8 PASS**.
- `out/qa/stage16_asset_transactions_smoke.exe .`: **PASS** on isolated copies of real XML YMAT and .nvehicle (CAS conflict, typed field edit, Undo/Redo, path traversal/invalid value).
- `out/qa/stage15_vehicle_xml_smoke.exe --v4 tests/fixtures/mahir_mt28_handling_v4.nvehicle`: **PASS**.
- `tools/dev/generate_engine_api_script_contracts.py --check`: PASS.
- `git diff --check` on affected source paths: PASS.
- Latest asset service source separately rebuilt and linked into the isolated Stage 16 QA executable, test repeated PASS.

NOT VERIFIED:
- Full fresh linked Qt Editor and Player production binaries.
- Running GUI with Scene vs Material/Vehicles Undo/Redo interleaving, scene switches, native Colliders and Pawn possession edits.
- GPU D3D12/Vulkan render parity and actual frame time/p95/p99 / leak and mod load benchmarks.
- Live Player Mod Host lifecycle integration, module script VFS manifest UI and event coupling.
- Remote modifications currently remain uncommitted. No push, no full repo reset; substantial unrelated dirty worktree retained.

## Recommended continuation

1. Add GUI acceptance tests for composite commands/Undo timeline and explicitly exercise Colliders/Player auto-possess across two Pawns.
2. Attach Player Mod Host to actual Player lifecycle with project manifest/policy and frame event delivery; verify isolated engine API permissions.
3. Clean build into a new build output directory to avoid locked production DLLs; run Editor + Player smoke on both D3D12 and Vulkan, profile FPS/frametime p95/p99 and V8 heap before/after active mod reloads.
