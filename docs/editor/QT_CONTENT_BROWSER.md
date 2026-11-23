# NorthStarCpp — Qt Content Browser

Updated: 2026-11-20. This document describes the Content Browser in the **current Qt Editor**. The early standalone-browser/Win32 migration milestone from 2026-11-14 is historical and is not the present integration model.

## Where it runs

The Content Browser is `QtContentBrowser : QWidget` in `engine/northstarcpp/modules/editor/qt_content_browser.cpp`. It is **embedded as a dock** of `northstarcpp_editor_qt.exe`; `qt_editor_main.cpp` includes content-dock and multi-dock smoke paths. A separate `northstarcpp_asset_browser` Qt target remains useful for browsing assets independently. These are two hosts of the browser widget, not two competing asset catalogs.

The shared C++ asset catalog lives in `engine/northstarcpp/modules/editor/asset_catalog.cpp`. Qt UI code must use its catalog, VFS/asset services and editor transactions, not bypass those services to create a second game-resource system.

## Current UI and authoring surface

The browser exposes project/shared content roots, folder navigation, search and filters, grid/list asset cards, asset-type icons, resource details and previews, import, rename, duplicate and create-folder workflows. NEF8 dictionaries may expose nested entries; opening an entry must preserve the **full asset reference**, including its dictionary member, rather than always choosing the first element.

Project-local scripts in `assets/scripts/` are ordinary project assets and can be edited through the text/code editor. Engine-owned `sharedAssets` and project-local `assets` retain separate origins and layered VFS resolution. See [VFS and shared resources](../assets/VFS_SHARED_ASSETS.md) and [Scripting API](../scripting/SCRIPTING_API.md).

For current content-dock behavior, inspect `qt_editor_window_content_docks.cpp` and `qt_editor_main.cpp`. The browser exposes `setEditorDockMode()`, `setSharedContentRoot()`, `setProjectScene()`, `revealAsset()`, and catalog query/selection methods.

## Resource processing

The catalog enumerates relative asset paths; NEF8 resources, thumbnails and material preview paths use native asset/preview services. The shared icon artwork is delivered via the engine's VFS/NSP where configured, rather than requiring hard-coded Windows Shell icons; see [NSP UI resources](../ui/NSP_UI_RESOURCES.md). Asset packaging/cooking and runtime residency are separate from UI indexing; a catalog entry alone is not proof that its GPU resource is resident.

The editor must preserve selected dictionary-member identity for YMAT, YDD, YTD, YMT and YCD entries as applicable. Editable YMAT sources follow the [XML-only contract](../materials/YMAT_XML_ONLY_MIGRATION_2026-11-18.md); a display preview is not a substitute for save/reload verification.

## Build and QA

From the repository root:

```powershell
.\northstarcpp.cmd configure
.\northstarcpp.cmd build
.\northstarcpp.cmd test
```

Use the content-dock and asset-browser test cases registered in `CMakeLists.txt` / `qt_editor_main.cpp` for narrower troubleshooting. Record the actual build directory, executable, selected renderer, and current pass/fail outcomes.

**Acceptance boundary:** the Qt docking and browser implementations are present in source. This does not claim complete transactional Undo/Redo coverage, GPU preview parity, multi-editor external-edit consistency, or clean-machine distribution acceptance; consult [Current Status](../CURRENT_STATUS.md).
