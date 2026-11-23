# NorthStarCpp — Engine API scene queries and asset metadata (Stage 6)

Date: 2026-11-19. Status: integrated local source, build + targeted regression completed.
No production dist replacement; no commit or push.

## Target architecture

`Engine / Authoring state → EngineApiRegistry → Native Qt panels / trusted V8 Editor Host / SDK clients`

The Editor remains in Qt for docking and controls. It does not maintain a
parallel JavaScript copy of the scene; native panels and the Script Console
resolve public, versioned services. The Player never receives Editor APIs.
Script Console grants editor metadata reads explicitly; scene writes remain
a distinct entity-scoped checkbox.

## New public C++ scene-query service

`engine/northstarcpp/modules/api/include/northstarcpp/editor_scene_query_api.hpp`

New `IEditorSceneQueryApi` at registry name `engine.editor.scene.query`,
provider `northstar.editor` 1.0, Editor-only context.

Separate read-only service prevents a binary-incompatible change to
`IEditorSceneApi` 1.0 (existing `listObjects` and transactional
`renameObject`). Query methods:

- `summary()`: current authored scene name/version, counts of
  objects/components/layers/cells/volumes/portals, selected object ID,
  unsaved-change flag.
- `getObject(uint64_t)`: optional, detached authored object metadata:
  stable ID/parent, name, layer, cell, room, VFS asset and script reference,
  position, rotation, scale, mass, size, color, visibility, collision flag.
- `listComponents(uint64_t)`: authored type/version/payload-byte count
  for that stable entity; ID 0 requests scene-level components.
  Unknown nonzero entity IDs fail. No binary component payload is exposed.

Both Qt and V8 use the same backing C++ query service. The adapter runs
each query on the Editor GUI thread using the existing, bounded
`qt_editor_scene_api.cpp` dispatcher; reads are detached before
returning to the V8 worker. No native Scene pointer or provider vtable
crosses the boundary. Queued requests that cannot start within 2 s
are cancelled. In-flight requests are awaited after starting to avoid
false failure reports for committed edits.

**First native UI migration:** `QtEditorWindow::updateAll` now obtains
the actors/version status from `IEditorSceneQueryApi::summary()`, not
by directly reading the scene document. Outliner rename continues to
use the public `IEditorSceneApi` transaction service.

## Trusted V8 script surface

The following methods exist only when the host grants editor metadata read:

```javascript
engine.editor.scene.getSummary()
engine.editor.scene.getObject("17")
engine.editor.scene.listComponents("17")
engine.editor.scene.listComponents("0") // scene-level components
```

Stable IDs are decimal strings to avoid JavaScript 53-bit integer
precision loss. Missing `getObject` returns null. The result
tree in Editor Script Console can inspect all returned JSON properties.

Permission enforcement:
- Untrusted Player scripts do not bind Editor methods.
- Editor metadata read is OFF by default.
- Write grant remains separate, bound to one stable ID.
- No arbitrary native pointers, component binary payloads or disk file
  contents are exposed.
- Any result larger than 1 MiB is rejected.
- Metadata calls can still fail while the main thread is busy or the
  Editor Host is closing; those failures are reported as script errors.

## Existing asset catalog, now usable from V8

The existing `IAssetCatalogReader` already publishes immutable project
and shared snapshots to the Editor registry. The V8 bridge now exposes
bounded paginated metadata on top of them:

```javascript
engine.editor.assets.project.count()
engine.editor.assets.project.listPage(0)
engine.editor.assets.shared.count()
engine.editor.assets.shared.listPage(0)
```

Page size: 128 records; zero-based `pageIndex`, non-negative integer.
A page beyond the last record returns `[]`. Each record includes
`path`, `name`, `kind`, `directory`, `reference`,
`sizeBytes` (decimal string), `modifiedEpochMs` (decimal string), and
`virtualChildCount`. Values are read from the indexed snapshot without
filesystem rescanning or exposing physical paths, and the serialized
response is capped at 1 MiB.

The generated TypeScript API declarations and C++ method inventory
are regenerated from `schemas/engine_api_script_contracts.json`
using `tools/dev/generate_engine_api_script_contracts.py`.
`getObject()` is correctly typed as nullable. Future generation must
continue into binding dispatch, permissions and C++ Reflection itself;
today the scene methods use explicitly reviewed Editor V8 adapters.

## Verification

- `ninja -C out/build -j 2 northstarcpp_editor_qt`: PASS; linked Qt Editor and Player.
- Qt Script Console integration CTest: PASS (real V8, metadata grant,
  summary, object transforms, components, absent IDs, rename and Undo/Redo).
- Qt Editor Authoring: PASS.
- NSP Verify, Scripting ABI, VFS Sessions: PASS.
- Standalone scene-query API thread/host-lifetime test and mock V8
  bridge asset-page tests: PASS.
- 7/7 independent CTest checks PASS, including TypeScript generator
  source-of-truth drift verification.

Warnings about Ninja rebuilding its dependency log were nonfatal; because
the repository is concurrently modified during other work, a completely
serialized clean production build is still recommended.

## Remaining work for a fully script-driven editor

1. `engine.editor.commands`: typed multi-field transactions, per-resource
   permissions, base-revision verification, batch Undo/Redo and audit data.
2. Move Details Property writes, gizmos, prefab hierarchy changes and
   scene selection commands from Qt callbacks to that transaction service.
3. `engine.editor.materials` and `engine.editor.vehicles` authoring APIs,
   with C++/V8 binding parity and shared Editor UI use.
4. Read-only engine runtime service queries: renderer/physics/animation/
   audio/provider diagnostics and telemetry, provider-independent
   snapshots, rates and lifecycle management.
5. Generate method adapters and SDK TS/types from authoritative C++
   Reflection schemas, including granular capability metadata.
6. True external native DLL/SO pinning and hot unload barriers, isolated
   tests of real binary removal, and safe cancellation of native jobs.

This Stage 6 does not claim the entire editor has migrated.
