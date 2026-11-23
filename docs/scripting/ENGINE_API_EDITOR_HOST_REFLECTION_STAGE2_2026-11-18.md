# NorthStarCpp — Unified Engine API / Stage 2

Date: 2026-11-18. Status: source-level integration with isolated C++/Qt
compilation; full Qt GUI acceptance and distribution are still pending.

## Changes

- QtEditorWindow owns a shared EngineApiRegistry. Trusted in-process tools
  can retrieve the registry through engineApiRegistry().
- The main Content Browser publishes engine.editor.assets.project and
  engine.editor.assets.shared. Secondary tabs and Content Drawer consume the
  same host scope without publishing duplicate services.
- IAssetCatalogReader provides read-only count, find, records, get and list.
  Browser folder tree, grid filtering and selection metadata use the service,
  falling back to local catalog during standalone/not-yet-indexed operation.
  Actual filesystem mutation, thumbnails and backing-file resolution continue
  through existing authoring internals.
- EngineApiRegistry::publishOwned returns a move-only Lease. Generation IDs
  prevent stale lease destruction from unregistering a newer publication.
  Existing references retain shared ownership across replacement/unregister.
- IComponentReflection wraps existing SceneComponent schema registration and
  typed reads. Qt component inspector displays recognized UInt32/Float32 fields
  as read-only detail rows. The existing edit dialog uses the public schema
  and read methods but retains existing validated write/undo behavior.

## Verification

- Standalone GCC 16.2 C++17: engine_api_registry_smoke 1/1 PASS (CTest).
  Includes provider override, lease lifetime, outdated token, runtime/editor
  visibility, NEF8 references, and concurrent resolver reads.
- Individual Qt translation units compiled successfully using the configured
  project compiler: qt_content_browser.cpp, qt_editor_window.cpp,
  qt_editor_window_inspector_workspace.cpp and
  qt_editor_window_content_docks.cpp.
- git diff --check passed on changed tracked Qt files.
- Full northstarcpp_editor_qt build failed in pack_nsp.py because
  sharedAssets/api/weapon/inventory.js changed during resource packaging.
  Keep the packaging integrity check enabled. This is not a C++ compiler
  error; production binary was not replaced.

## Remaining

1. Provider fallback stack, native plugin residency and stable DLL/SO C ABI.
   A public C++ registry and shared_ptr alone do not prevent code unload
   while a plugin vtable is still in use.
2. Capability-controlled, generated V8/TypeScript bindings; no new script
   access has been enabled yet.
3. Unified mutation commands (Undo/Redo, validation, permissions), indexed
   pagination and snapshot invalidation events.
4. Full reflective property editing (enums/vectors/constraints) and visual
   acceptance on the actual Qt Editor.
5. Measure UI latency/memory, multi-tab source synchronization and reload QA.

No commit/push, no dist replacement. Other dirty-tree changes were retained.
