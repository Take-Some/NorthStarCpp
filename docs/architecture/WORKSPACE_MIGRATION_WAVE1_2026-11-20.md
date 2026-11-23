# NorthStarCpp — Workspace Migration Wave 1

Date: 2026-11-20. Scope: first-party source layout; no GTA V implementation or assets copied.

## Physical moves

| Owner | Previous location | Current location |
| --- | --- | --- |
| Materials QA | tests/material_functions_smoke.cpp | tests/materials/material_functions_smoke.cpp |
| Materials QA | tests/material_graph_typed_smoke.cpp | tests/materials/material_graph_typed_smoke.cpp |
| Materials QA | tests/material_graph_hlsl_smoke.cpp | tests/materials/material_graph_hlsl_smoke.cpp |
| Tools QA | tools/check_english_text.py | tools/qa/check_english_text.py |
| Tools QA | tools/check_ui_hlsl.py | tools/qa/check_ui_hlsl.py |
| Tools QA | tools/verify_nac_import.py | tools/qa/verify_nac_import.py |
| Editor Content Browser | modules/editor/qt_asset_card_delegate.cpp | modules/editor/content_browser/qt_asset_card_delegate.cpp |
| Editor Content Browser | modules/editor/qt_asset_card_delegate.hpp | modules/editor/content_browser/qt_asset_card_delegate.hpp |

The editor paths are relative to engine/northstarcpp/.

All affected CMake source paths and Qt includes were updated. Moved Python tools resolve the repository root at their new depth. Target names, public API and provider ABI were left unchanged.

## Repeatable guard

```powershell
python tools/dev/migrate_workspace_wave1_20261120.py --check
python tools/verify_architecture.py --json
cmake --preset release
ctest --test-dir out/build -R northstarcpp_workspace_migration_wave1 --output-on-failure
```

The one-time migration script can apply a clean migration and restore touched files on an error. Do not rerun --apply after successful relocation. CTest checks the resulting paths without moving files.

## Validation

- Physical migration: PASS (8 files).
- Architecture verifier: PASS (26 modules, 30 targets).
- CMake configure/generate: PASS (Release, GCC 16.2.0).
- Syntax-only builds using actual CMake compile commands: PASS for the three material tests, Qt asset card delegate, and five editor consumers.
- Python syntax: PASS for the moved QA scripts and migration tool.
- Real GCC object compilation using CMake-generated commands: PASS for the three relocated material tests and `qt_asset_card_delegate.cpp`.
- Selected CTest suite: PASS (3/3): `northstarcpp_architecture_layout`, `northstarcpp_workspace_migration_wave1` and `northstarcpp_documentation_audit`.
- Qt consumers: PASS syntax checks on five affected translation units.

These are configuration and compile checks, not full linking, CTest runtime or graphical validation. Production dist was not replaced; no commit or push.

## Further decomposition

Continue moving isolated test families, specialized QA tools and editor components in small auditable batches. Preserve source/target ownership in architecture/module_catalog.json, register all CMake and CTest paths in the same change, and verify actual Editor/Player runtime before release.
