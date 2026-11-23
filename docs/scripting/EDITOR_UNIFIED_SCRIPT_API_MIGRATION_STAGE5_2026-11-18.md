# NorthStarCpp — Unified Editor API / Script-First Migration, Stage 5

Date: 2026-11-18
Status: **incremental source implementation, not the completed full-editor migration**.

## Non-negotiable architecture

`Engine Core → Public Engine API → Editor Host / native tools / V8 scripts / external plugins`

The Qt framework is responsible for presentation, docking, keyboard shortcuts,
viewport hosting, and scheduling Qt-specific work on the GUI thread.
Domain operations and authored scene data must be provided by engine-owned,
versioned APIs. All built-in tools use those same public services instead of
independent private copies of engine business logic.

A script-first editor DOES NOT mean driving every mouse event through V8 or
moving Qt Widgets into a JavaScript host. Both Qt builtin tools and V8 scripts
are consumers of the same Engine API contract. This avoids an expensive,
unsafe JS round-trip for per-frame viewport rendering, input and gizmo deltas.

## This stage: first script-authorable scene transaction

### Public C++ contract

`engine/northstarcpp/modules/api/include/northstarcpp/editor_scene_api.hpp`

- `IEditorSceneApi::listObjects()`: stable authored IDs, object names,
  visibility, detached by value; no native Scene pointer.
- `IEditorSceneApi::renameObject(id, name)`: one validated transaction
  applied by the editor host and recorded in its existing Undo/Redo history.
  Unknown IDs or invalid names fail before the history is changed. No-op
  rename produces no extra history checkpoint.
- The native `EngineApiRegistry` publishes this as
  `engine.editor.scene` provider `northstar.editor` version 1.0.

### Qt thread adapter

`qt_editor_scene_api.hpp/.cpp` marshals operations to the Qt editor
GUI thread. A background V8 worker never directly reads or mutates a
`Scene`. Pending requests that cannot start within 2s are cancelled before
the callback can touch the scene. Started transactions are awaited until
completion to avoid reporting failure for operations that commit later.
The service holds a host-lifetime flag; the QtWindow stops the console
worker and revokes the service before releasing its scene and undo history.

This is **not** a general asynchronous command queue for long-running work.
Commands requiring blocking IO, provider reentrancy, cancellation during
execution, or multiple changes per transaction need a dedicated scheduler
and explicit progress/rollback model.

### Builtin tool migration

The Outliner inline rename action now resolves
`engine.editor.scene` and uses `renameObject`, rather than directly
altering `scene_.objects`. The same API is consumed by the V8 Console.
The existing transaction/undo model remains authoritative.

### V8 surface and granular permissions

Contracts are added to
`schemas/engine_api_script_contracts.json` and generated as C++ inventory
plus TypeScript in `sdk/types/northstar-engine-api.generated.d.ts`.

```typescript
engine.editor.scene.listObjects(); // requires editor metadata read

engine.editor.scene.renameObject("17", "New Actor Name");
// requires metadata read + explicit rename grant for stable ID 17
```

The isolated Editor Script Console has an additional **Allow rename of one
scene object** checkbox and an editable decimal stable entity ID.
All scene write grants are OFF by default, and reads also need an explicit
grant. A V8 context is recreated when capability or allowlisted target
changes. The script binding independently validates the requested target
ID before calling the host. A different ID is denied even when editing
is enabled. The engine's `validate_scene` runs before committing.

IDs are strings in the TypeScript API to retain full uint64 precision;
C++ interfaces keep `uint64_t`. The script receipt contains only
`changed`, `entityId`, `transactionId`, and `operation`.
The actual target name is not logged by the script bridge.

This first-grant UI is deliberately scoped: it does not provide global
`scene.write`, direct filesystem access, plugin unload, material mutation,
or unrestricted component writes.

## Migration coverage / remaining

| Builtin tool | Current source of authority | Status |
| --- | --- | --- |
| Editor startup / service discovery | `EngineApiRegistry` | Shared |
| Content Browser listing/filtering | `IAssetCatalogReader` | Partly shared |
| Details component schemas | `IComponentReflection` | Read-only shared |
| Outliner rename | `IEditorSceneApi::renameObject` | Migrated in source |
| V8 Editor Console scene read/rename | `IEditorSceneApi` and explicit grants | Added in source |
| General Details property writes | Legacy `editScene` and authoring callbacks | NOT migrated |
| Multi-object authoring and gizmos | Legacy `editScene`/History and C++ viewport | NOT migrated |
| Materials / YMAT Graph | Existing material authoring domain | NOT migrated |
| Vehicle properties / attachments | Existing vehicle authoring domain | NOT migrated |
| External native plugin unload | Existing loader plus in-process residency tokens | NOT hardened |
| Generic TS/reflection generator | JSON contract inventory | Not all APIs |
| Transactional Editor Commands | First typed rename transaction, existing Undo/Redo | Not generalized |

### Recommended next slices

**P0:** Extract and publish a versioned `engine.editor.commands`
transaction executor with typed operation batches, actor/component ownership,
per-resource ACLs, optimistic revision checks, atomic validation, idempotency,
Undo/Redo group IDs, detailed audit events, and cancellation tokens.

**P0:** Move all Details/Outliner entity property writes to this executor,
then component field editing and asset assignments. Do not route every
property change as a separate Undo transaction.

**P1:** Publish `engine.editor.materials`, `engine.editor.vehicles`, and
`engine.editor.assets.commands` with the same transaction infrastructure;
migrate the built-in Qt panels before enabling V8 mutation methods.

**P1:** Generate TypeScript/V8 adapters from annotated C++ Reflection
rather than separate manually maintained JSON contracts; generate
capability and effect metadata and permission tests together with bindings.

**P0:** Implement actual DLL/SO loader-held residency, stable C ABI,
unload barriers and external hot-reload concurrency tests.

## Verification and unresolved QA blocker

- Standalone C++ + Qt Core suite:
  **5/5 passed**, including `editor_scene_api_thread_smoke`
  (thread marshaling, no-op undo prevention, exception forwarding,
  pending-command timeout cancellation, host teardown).
- Modified Qt translation units were compiled directly and passed.
- TypeScript/C++ generation `--check` passed.
- In the configured build the existing Qt Editor EXE and Player were in use
  while resources changed concurrently. The shared NSP archive was denied
  replacement by Windows and a full rebuild could not be completed safely.
- An alternate QA editor executable was linked but produced warnings about
  different sizes of a VFS static-local registry across older/newer object
  files. Launching that *mixed-artifact* executable failed with
  Windows exit `0xC0000005`. **The new real-V8 rename/Undo/Redo smoke
  is NOT confirmed**. The problem must be triaged with a consistent
  VFS-header rebuild before claiming GUI acceptance.

The running user Editor and Player were deliberately left untouched.
No commit/push and no production dist replacement were performed.
