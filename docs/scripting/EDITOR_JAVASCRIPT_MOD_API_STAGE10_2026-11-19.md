# NorthStarCpp — Editor JavaScript API / Modding Foundation (Stage 10)

Date: 2026-11-19. Status: implemented in the development workspace and
validated with isolated Qt Editor QA. No commit, push or production dist update.

## Objective

The engine is the source of truth. Qt panels, permissioned JavaScript editor
extensions and eventually mod scripts consume shared, versioned `engine.*`
services and transaction contracts. Do **not** create a second mutable JS scene
model or grant scripts access to native C++ pointers or arbitrary plugin bytes.

### New versioned native service

`engine.editor.scene.data` / `IEditorSceneDataApi` in
`modules/api/include/northstarcpp/editor_scene_data_api.hpp`.

This is a **new interface**, intentionally separate from
`IEditorSceneApi` and `IEditorSceneQueryApi`, preserving their ABI.
All queries use the existing bounded Qt-thread dispatcher; results are
fully detached values.

- `listObjectsPage(pageIndex, expectedRevision)`: 128 objects per page;
  returns revision, total, page index, stable IDs, names and visibility.
  Pages beyond the end return an empty array, not an error.
- `getComponentFields(id, type, expectedRevision)`: registers only
  validated schema-defined `UInt32` and `Float32` fields. Returns
  entity ID, component type/version, exact field names, wire kinds and
  scalar values. Returns null for absent or opaque components.
  Duplicate matches and malformed schemas are explicitly rejected.
- Both require a **nonzero, current** authoring revision. If the scene
  changes between pages (by authoring commands), the caller must retry.
  `engine.editor.commands.getRevision()` supplies that revision.

### JavaScript and TypeScript API

Bound in the existing permissioned V8 Editor Script Console:

```javascript
const revision = engine.editor.commands.getRevision();
const actors = engine.editor.scene.listObjectsPage(0, revision);
const fields = engine.editor.scene.getComponentFields(
  actors.objects[0].id, "com.example.component", revision
);
```

`schemas/engine_api_script_contracts.json` is regenerated into
`sdk/types/northstar-engine-api.generated.d.ts` and the C++ method
inventory. The first actor's component type in the example must actually
be registered; otherwise `fields` will be null.

The existing full list method remains available for compatibility but
has a 4096-object limit. New tools and mods should use pages instead.

### Generated runtime method discovery

The shared Editor/Player JavaScript bridge exposes
`engine.registry.listMethods()`. Signatures are generated from the
same contract that produces the TypeScript SDK, including namespaces,
method names, typed arguments, return types, required permissions and
a caller-specific `granted` flag.

Runtime mods cannot discover Editor-only methods without an Editor
metadata grant. The Editor Script Console supplies its actual read,
entity-write and component-write grants to the discovery bridge.
Method discovery does not itself grant permission. `granted` indicates
the capability policy only; registered provider availability is queried
separately with `engine.registry.listServices()`.

```javascript
const methods = engine.registry.listMethods();
const writable = methods.filter(
  m => m.permission === "editor.entity.write" && m.granted
);
```

### Real Qt UI migration

In `QtEditorWindow::editComponent`, Details Properties now obtains
registered, validated scalar values from
`engine.editor.scene.data.getComponentFields()` rather than directly
reading the existing ECS component's bytes with its own Reflection
reader. The dialog remains native Qt. Writes still go through
`engine.editor.commands.execute()` with Undo/Redo and permission
policy; this avoids duplicate data access semantics.

The draft data of a component not yet added to a scene remains local
until it is committed. Raw hex editing is intentionally not projected
into the typed JavaScript API.

### Permission and safety rules

- The Editor Script Console's metadata read grant is disabled by default.
- No write methods or native blob contents are added by these queries.
- Large results are limited to 1 MiB, scene pages to 128 objects,
  component field arrays to 128 properties, and query arguments are
  validated and bounded before routing to Qt.
- Object and component IDs are decimal strings to preserve uint64
  precision, not JavaScript floating point numbers.
- A missing component, unregistered schema or invalid opaque payload is
  **not** turned into raw bytes for scripts.
- Existing V8 authoring commands require a separate actor-specific grant
  and, for component writes, an exact type/field grant. Commands are
  revision-checked and atomic.

### Verification

- `editor_scene_api_thread_smoke`: PASS; page and field reads on the
  owning Qt thread, worker dispatch, stale-revision rejection, opaque
  fallback and host-lifetime rejection.
- Standalone Engine API, startup, logs and generated-contract suite:
  **7/7 PASS**.
- Recompiled all 26 Qt Editor objects from one consistent class layout.
- Linked separate `northstarcpp_editor_qt_modapi_qa.exe`: PASS.
- `--editor-script-console-smoke`: PASS, exit 0. Includes real V8
  pagination, missing-component null, invalid-revision rejection.
- `--smoke`: PASS, exit 0. Includes real typed component field values
  returned to V8 and the Qt authoring workflow.
- Restored compile compatibility for another active branch's call to
  `gameplay::entity_index` by including its declaring header.

## Why this is still NOT a finished modular editor or mod loader

These JavaScript bindings currently run in the permissioned **Editor
Script Console**. The Player's mod runtime does not automatically gain
Editor-authoring capabilities. A complete JavaScript-first Editor needs:

1. Move the remaining Outliner, Gizmo/Details, Asset Browser, Material
   Graph and Vehicle Rig authoring operations onto shared Engine APIs.
2. Create a persistent project/mod JavaScript host with VFS-loaded
   script assets, declared capabilities, mod IDs, versioning, explicit
   lifecycle (load/reload/unload), and editor event subscriptions.
3. Generate dispatch, serialization, TypeScript and permission metadata
   from authoritative Reflection/IDL instead of manually maintaining
   some Qt-side script adapters.
4. Introduce real per-resource and per-method authorizations for project
   mods, state revision coverage for **all** legacy writes, and active
   native DLL lifetime controls; out-of-process isolation is necessary
   for untrusted machine code.
5. Instrument multi-provider integration/perf and perform full clean
   production packaging once active Windows processes release the
   shared `AssetManager.dll`.

Script example:
`sdk/examples/editor-scene-mod-api.js` (bounded, read-only,
paste into the Editor Script Console with metadata grant enabled).
