# NorthStarCpp — Unified Engine API / Editor Migration

Status: **Stage 1, source-level pilot** (2026-11-18). Not a production editor release.

## Architecture invariant

Engine Core is the single source of behavior. Qt is a windowing host, not
another implementation of engine functionality. Built-in editor tools and
third-party extensions should query the same versioned, provider-neutral
services. V8/TypeScript must eventually use the same service contracts through
capability-checked bindings, not through raw pointers or arbitrary native calls.

## Implemented in stage 1

- `engine_api_registry.hpp`: type-checked, versioned C++ in-process registry.
  - `ApiDescriptor`: name, provider, major/minor version and editor/runtime context.
  - `publish<T>`, `resolve<T>`, `describe`, `unpublish`.
  - Shared ownership protects outstanding calls during a service update.
  - Provider replacement is explicit, and major/version and C++ type mismatch is rejected.
- `editor_asset_catalog_api.hpp`: `IAssetCatalogReader` and
  `AssetCatalogSnapshot` without Qt or Win32 dependencies.
  - Read-only `count()`, copied `get()`, and prefix-scoped `list()`.
  - Records preserve NEF8 virtual child metadata and `asset_reference()`.
  - Prefix matching is path-segment-aware, not a raw substring match.
- `qt_content_browser.hpp/.cpp`: the Content Browser now publishes
  `engine.editor.assets.project` and `engine.editor.assets.shared`.
  `recordCount()` resolves the service through the registry.
  - Snapshots are prepared on the QtConcurrent index worker; publication is
    performed on the UI thread after the generation guard passes.
  - A cleared browser publishes empty snapshots.
  - Other browsing and mutation paths retain existing behavior.
- `tests/engine_api_registry_smoke.cpp` and
  `tests/engine_api_registry/CMakeLists.txt`: independent compiler smoke tests.

## Scope / what is NOT implemented

1. The registry is a **C++ in-process** contract, not yet a stable DLL/SO ABI.
   External native providers need an explicit C-ABI adapter and negotiated
   interface version, independent of C++ RTTI and STL ABI.
2. The registry currently belongs to a Content Browser instance. A host-wide
   service locator / scope manager and lifecycle-based owner registration are
   not yet wired into the Editor host or Player host.
3. No V8 binding to `engine.editor.assets.*` has been added. **Scripts do not
   yet have new access** merely because the C++ contract exists.
4. No capability tokens, permission grants, structured audit log, async
   cancellation or main-thread command marshaling is implemented in this pilot.
   `ApiContext` is a visibility boundary, not a security boundary.
5. Qt's Content Browser, Material Graph, Details, Outliner and Vehicle Editor
   have **not** been migrated wholesale. Only the asset count uses the
   registry; other browser operations still call the existing catalog directly.
6. Editor GUI and end-to-end Qt integration have not been built or manually
   acceptance-tested by this change. Production executable/dist not replaced.
7. Immutable snapshots duplicate catalog record data during reindex. Build
   them off the UI thread and profile memory use before exposing large catalogs
   to script; ultimately prefer a shared immutable index or paged queries.

## Next vertical slices

### Stage 2: real shared Editor service scope

- Move registry ownership to EditorHost/EngineHost, with explicit Editor vs
  Runtime scopes, service-provider handles and unload tokens.
- Make all Content Browser listing/filtering and selection inspection consult
  `IAssetCatalogReader`, while commands for mutation use a separately
  permissioned `IAssetMutationService` with transactions and undo.
- Specify immutable asset identifiers and paged `query` (limit/cursor, kind,
  source, search), snapshot generation, subscription to index invalidation.
- Measure index build latency, UI p95/p99, memory duplication and file count.

### Stage 3: Details and scene/component reflection

- Introduce `engine.editor.selection`, `engine.scene.components` and
  `engine.reflection` with schema-defined property access and metadata.
- Generate editor Details controls from the same schemas that serve script
  bindings. Retain Undo/Redo and deterministic serialization.
- Validate with a native built-in component and a third-party extension.

### Stage 4: scripts, extensions and rendering

- Add V8 adapters with explicit capabilities, lifetime handles, structured
  errors and main-thread scheduling. Generate `.d.ts` from API declarations.
- Route Material Graph and vehicle authoring through the same versioned APIs.
- Keep Qt as window/docking and OS integration host. Unified `engine.ui`
  controls and theme primitives provide visual parity across bundled tools
  and mods, without forcing all scripts to use Qt.
- Add external DLL/SO provider ABI negotiation, tests for replacement,
  fault isolation, hot reload and script sandbox permissions.

## Verification

Standalone test commands, from repository root:

```powershell
cmake -S tests/engine_api_registry -B tests/engine_api_registry/.build-ninja -G Ninja
cmake --build tests/engine_api_registry/.build-ninja
cmake --build tests/engine_api_registry/.build-ninja --target test
```

The first compilation succeeded and smoke execution returned
`engine_api_registry_smoke: PASS` after fixing a moved-descriptor
registration-key bug caught by the test.

Do not claim that an isolated C++ test validates the Qt host build, V8
exposure, script sandboxing, plugin ABI or end-to-end editor runtime.

## Preservation / release safety

Existing dirty-tree changes (renderer, AI, weapon, world, documents and
scripts) are outside this migration. No git commit/push or distribution
replacement is part of Stage 1.
