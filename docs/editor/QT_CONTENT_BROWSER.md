# NorthStarCpp — Qt Content Browser

Updated: 2026-11-28. This document describes the Content Browser in the **current Qt Editor**. The early standalone-browser/Win32 migration milestone from 2026-11-14 is historical and is not the present integration model.

## Where it runs

The Content Browser is `QtContentBrowser : QWidget` in `engine/northstarcpp/modules/editor/qt_content_browser.cpp`. It is **embedded as a dock** of `northstarcpp_editor_qt.exe`; `qt_editor_main.cpp` includes content-dock and multi-dock smoke paths. A separate `northstarcpp_asset_browser` Qt target remains useful for browsing assets independently. These are two hosts of the browser widget, not two competing asset catalogs.

The shared C++ asset catalog lives in `engine/northstarcpp/modules/editor/asset_catalog.cpp`. Qt UI code must use its catalog, VFS/asset services and editor transactions, not bypass those services to create a second game-resource system.

## Current UI and authoring surface

The browser exposes project/shared content roots, folder navigation, search and filters, grid/list asset cards, asset-type icons, resource details and previews, import, rename, duplicate and create-folder workflows. NEF8 dictionaries may expose nested entries; opening an entry must preserve the **full asset reference**, including its dictionary member, rather than always choosing the first element.

Project-local scripts in `assets/scripts/` are ordinary project assets and can be edited through the text/code editor. Engine-owned `sharedAssets` and project-local `assets` retain separate origins and layered VFS resolution. See [VFS and shared resources](../assets/VFS_SHARED_ASSETS.md) and [Scripting API](../scripting/SCRIPTING_API.md).

Project and Engine Shared Assets index independently. You can reveal a project model and choose **Select Actors Using This Asset** while the shared catalog is still indexing. To browse rig data, choose **Skeletons** from the asset type filter.

Native tools can use `find_asset_reference(catalog, reference)` with either the live catalog or a read-only snapshot. It accepts a virtual path, a dictionary or audio member such as `vehicle.nac@track-42`, or a compiled `engine-api://` script reference.

### Drawer and asset navigation

**Ctrl+Space** toggles the transient Content Drawer. **Dock in Layout** creates an independent Content Browser tab and keeps the drawer's selected Project or Engine Shared source, folder, search query, asset type, collection, sort order and current asset. Selection is restored when that source finishes indexing; filters stay active, and a missing asset is not substituted from the other source. Explicit row selection, folder, source or filter changes cancel an outstanding selection restore.

**Ctrl+B** invokes **Assets > Find Actor Asset in Content Browser** for the selected scene actor. It uses the existing scene-reference reveal path, including project overrides of shared assets. The action remains available through command search and shortcut customization and is inactive during embedded play.

For current content-dock behavior, inspect `qt_editor_window_content_docks.cpp`, `qt_editor_window_inspector_workspace.cpp` and `qt_editor_main.cpp`. The browser exposes `setEditorDockMode()`, `setSharedContentRoot()`, `setProjectScene()`, `revealAsset()`, and catalog query/selection methods. Hosts copying a browser view install matching content roots, then use `captureViewState()` and `restoreViewState()`. Refreshing a browser with no mounted roots reports an empty, ready catalog.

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

Use the content-dock and asset-browser test cases registered in `CMakeLists.txt` / `qt_editor_main.cpp` for narrower troubleshooting. The existing `--content-dock-smoke` covers filtered drawer promotion during asynchronous indexing, project-source selection, absence of cross-source fallback, newer navigation or row selection taking precedence over a pending restore, the Ctrl+B default and empty-catalog readiness. It uses an isolated settings profile. Record the actual build directory, executable, selected renderer, and current pass/fail outcomes.

**Acceptance boundary:** the Qt docking and browser implementations are present in source. This does not claim complete transactional Undo/Redo coverage, GPU preview parity, multi-editor external-edit consistency, or clean-machine distribution acceptance; consult [Current Status](../CURRENT_STATUS.md).
