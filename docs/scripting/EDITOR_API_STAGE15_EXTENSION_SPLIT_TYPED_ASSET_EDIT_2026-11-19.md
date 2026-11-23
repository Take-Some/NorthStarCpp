# NorthStarCpp — Editor API Stage 15: Extension TU Split, Scene P0 Audit, Typed Asset Editing

Date: 2026-11-19
Project: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Status: local sources, not deployed, no commit/push.

## P0 — Editor Extension Host physical split

Former mixed `qt_editor_script_console.cpp` now comprises:
- `qt_editor_script_console.cpp/.hpp`: interactive REPL, Qt permission widgets, delegation to Editor-owned controller
- `qt_editor_extension_controller.cpp/.hpp`: persistent editor V8 worker, VFS lease, project switching, watcher/debounce, event delivery, generation invalidation, independent load/unload actions
- `qt_editor_script_bindings.cpp/.hpp`: bounded typed Editor API adapters, exact authorization checks, manifests

CMake source list includes the new translation units. All three passed targeted Qt compiler syntax/type checks. Mods can load without opening Script Console (read-only View action). File watcher remains active when a valid index has all extensions disabled.

## P0 — Scene commands and audit

- Gizmo release already commits the high-frequency preview to Editor Commands with one Undo checkpoint; no redundant implementation added.
- Scene V3 outliner command conversions completed for multi-selection transform paste, mass visibility operations, detach/attach hierarchy and layer association, including 128-command atomic batch safety.
- Scene V3 Details: native `bind_visual_prefab` command and `replace_component` for light properties.
- V1/V2 compatibility fallbacks retained.
- Remaining direct Scene V3 mutations include composite collider authoring and generation, asset remapping, some Player Blueprint edits and complex inspector paths. They need dedicated typed transaction operations; full P0 Editor API parity is not claimed.

## P1 — Material XML transactions (foundation)

- Existing `qt_material_library_edit.cpp/.hpp` uses canonical NEF8 XML YMAT writer.
- Added SHA-256 resource revision lookup, optional expected-revision compare-and-swap **under the same QLockFile as the writer**, and strict revision-checked atomic full-file restore with matching material count, names and ordering.
- Added CAS+restore regression cases in `tests/qt_material_library_edit_smoke.cpp`.
- The material writer and updated test compile with the configured Qt compile commands.
- Full runtime test build did not complete within the build timeout (dependency rebuild); CAS/Undo runtime acceptance is **not** verified. Resource restore is a primitive, not a project-wide Material Graph public API with stacked Undo/Redo.

## P1 — Typed .nvehicle authoring (foundation)

- Added `vehicle_rig_authoring.hpp` with a bounded typed in-memory XML patch function. Supports whitelisted rig, indexed wheel/suspension, handling and traffic scalar attributes; does not mutate files.
- Re-parses before and after with the engine parser, verifies wheel/door/seat topology and rejects physically invalid wheel radius or suspension fields.
- Updated `tests/vehicle_rig_xml_smoke.cpp`.
- Compiled isolated `out/qa/stage15_vehicle_xml_smoke.exe` and executed MT28 V2 and V4 cases successfully. No production DLL replaced.
- Filesystem commit, versioned Undo/Redo and integration into `IEditorVehiclesApi` remain P1.

## P1 — Mod dependencies, enablement and permission audit

- Extended `Manifest` with `dependencies: string[]` and `enabled: bool` (default true for legacy indexes); changes are included in V8 context trust-boundary checks.
- `read_extension_index()` recognizes optional `dependencies`/`enabled`. Disabled extensions do not require approval merely to remain listed, but declared permission names are still validated.
- `ProjectService::reconcile()` validates full manifest index and rejects dependency cycles, topologically loads dependencies first, revokes disabled/removed extensions, rejects dependents if missing/disabled/failed prerequisites, preserves independent healthy extensions, and returns `PermissionAudit` metadata.
- Updated headless extension smoke to validate dependencies, disable/revoke, missing/cyclic manifest, grant audits. Headless smoke built and passed; CTest Engine API suite 8/8 passed.

## QA

PASSED:
- `-fsyntax-only` for controller, bindings and console split, Editor Commands, Inspector, Workspace Signals, material library writer and test, vehicle XML test.
- Headless `script_extension_host_smoke` with new dependency scenarios.
- `ctest --test-dir tests/engine_api_registry/.build-ninja --output-on-failure`: 8/8.
- `tools/dev/generate_engine_api_script_contracts.py --check`.
- Isolated vehicle XML test executable: v2 and v4 PASS.
- `git diff --check` on affected tracked files.

NOT VERIFIED:
- Full Qt Editor/Player linked build; installed binary replacement; running Editor GUI extension load/hot reload, real Scene Undo, D3D12/Vulkan effects with mods, p95/p99 perf and memory.
- Qt material runtime CAS/Undo test: target rebuild timed out. Source compiles, but runtime acceptance pending.
- Full XML YMAT public API registered in EngineApiRegistry (only low-level CAS/Undo primitives added).
- Full typed `.nvehicle` document commit/Undo service in EngineApiRegistry.
- Player gameplay-only JavaScript Mod Host.

All changes local. Unrelated working tree content unchanged; no commit or push.
