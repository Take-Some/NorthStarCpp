# NorthStarCpp — Workspace Migration Wave 2

Date: 2026-11-20. Source version: 0.8.0-alpha.

## Physically relocated sources

| Owner | Files | New path |
| --- | --- | --- |
| Rendering QA | render_effect_contract_smoke.cpp, render_cascaded_shadows_smoke.cpp, render_d3d12_texture_pool_smoke.cpp | tests/rendering/ |
| Physics QA | physics_residency_smoke.cpp, physics_surface_material_smoke.cpp | tests/physics/ |
| Animation QA | skeletal_animation_smoke.cpp, skeletal_asset_interop_smoke.cpp | tests/animation/ |
| World QA | world_foundation_smoke.cpp, scene_hlod_baker_smoke.cpp | tests/world/ |
| Qt Content Browser icons | qt_nsp_icons.cpp, qt_nsp_icons.hpp | engine/northstarcpp/modules/editor/content_browser/ |
| Qt diagnostic warnings | qt_asset_warnings.cpp, qt_asset_warnings.hpp | engine/northstarcpp/modules/editor/diagnostics/ |

Total: 13 tracked, previously clean files. CMake source paths, editor/test includes, test-relative engine headers, architecture evidence and CTest registration were updated. Public API, provider ABI and CMake target names remain unchanged.

## Validation

- Wave 2 migration check: PASS, 13 moved / 0 issues.
- Architecture validation: PASS, 26 modules / 30 targets.
- Release CMake configure and generate: PASS, GCC 16.2.0.
- GCC syntax checks: PASS, 16/16 selected C++ units.
- Selected binaries linked: Render, World, Physics Residency, Skeletal Animation, Qt Asset Warnings, Qt NSP Icons, Scene HLOD.
- CTest acceptance set: PASS for architecture, wave 1, wave 2, docs, Rendering, World, Physics Residency, Animation, Qt warnings and Qt icons.
- Qt Editor full target build: PASS. Linked the current Player dependency.
- Qt Editor --smoke: PASS, exit 0.
- Qt Editor --engine-shared-content-smoke: PASS, exit 0.
- Qt Editor --content-dock-smoke: PASS, exit 0.
- Qt Editor --player-check (Editor -> Player temporary scene): PASS, exit 0.

## Compatibility issues found and fixed

The Qt NSP Icons test still expected JSON, but default_menu.nui uses the current NUI V3 XML contract. The test now checks XML via QXmlStreamReader; engine asset loading was not changed.

The Content Dock smoke checked root entries before asynchronous indexing completed and expected the previous catalog to disappear immediately on a project switch. It now waits for the existing indexReport signal and validates actual Beta asset selection after indexing. Three root entries are Project Assets, Engine Shared Assets and Favorites. Content Dock QA passes.

## Remaining limitations

This is not a full engine-wide CTest, renderer hardware parity or production deployment. The Editor smoke logged nonfatal QFileSystemWatcher access-denied warnings for transient QA directories; watcher teardown needs a separate investigation. Build outputs and shared NSP were regenerated inside out/build; user Projects and production dist were not migrated or overwritten. No commit or push.

## Reproducibility

```powershell
python tools/dev/migrate_workspace_wave2_20261120.py --check
python tools/verify_architecture.py --json
cmake --preset release
cmake --build --preset release --target northstarcpp_editor_qt --parallel 4
ctest --test-dir out/build -R "northstarcpp_(workspace_migration_wave[12]|architecture_layout|documentation_audit)" --output-on-failure
```

Do not rerun migration --apply after success. Continue decomposition in small, reviewable groups while preserving architecture/module_catalog.json as the single owner registry.
