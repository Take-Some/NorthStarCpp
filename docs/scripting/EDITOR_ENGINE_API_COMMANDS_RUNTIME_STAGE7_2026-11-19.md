# NorthStarCpp Editor Engine API — Stage 7 (commands / materials / runtime)

Date: 2026-11-19. Status: local source integration and targeted QA completed.
No commit/push. No production dist replacement.

## Architecture

Core/Scene/ModuleLoader → EngineApiRegistry (versioned services) →
trusted Qt panels AND permissioned V8 Editor ScriptRuntime.

Do not create a separate "JavaScript scene model". Qt is a UI consumer;
the public engine services own query and mutation semantics. Direct
renderer/physics and high-frequency gizmo event loops stay native.

## engine.editor.commands (public C++ v1)

Sources:
- `engine/northstarcpp/modules/api/include/northstarcpp/editor_commands_api.hpp`
- `engine/northstarcpp/modules/editor/qt_editor_window_commands.cpp`
- `qt_editor_scene_api.hpp/.cpp`: Qt GUI-thread dispatcher.

The C++ API provides:
- `revision()` — current monotonically increasing Editor authoring revision.
- `execute(EditorCommandBatch)` — one validated, copy-on-write transaction,
  capped at 128 operations, committed atomically with one Undo checkpoint.
- `expected_revision=0` means latest only for trusted C++ UI panels.
  A nonzero stale revision rejects the entire batch.
- Supported native operations: rename, set position, set rotation, set scale,
  assign/clear YMAT material.
- Every entity is resolved by stable authored uint64 ID, never an ECS handle.
  Invalid actors, UTF-8 names, NaN/inf/out-of-range transforms,
  nonpositive scale and invalid material reference syntax reject the batch.
- Calls are marshaled to the Qt main thread; queued requests expire after
  2 seconds if not started. No partial commit on validation errors.
- Requests while a gizmo drag is in progress are rejected.
- The public `IEditorSceneApi` v1.0 remains intact and now routes
  `renameObject` through this command transaction path.
- The native Material Picker uses the same engine command provider after
  checking reference availability in project/shared content.

V8 grant:
- `Allow editor metadata reads` is OFF by default and required for queries.
- `Allow commands on one scene object` is OFF by default and needs
  one explicitly selected decimal actor ID.
- `engine.editor.commands.getRevision()`: string (precise uint64).
- `engine.editor.commands.execute(operations,expectedRevision)`:
  expectedRevision MUST be a nonzero decimal string and match the live
  revision. Operations can address only the allowlisted ID. Rename and
  position/rotation/scale are currently allowed; material, component,
  filesystem and other resource mutations are NOT exposed to scripts.

Example:

```javascript
const actorId="17"; // Replace with a real stable ID from listObjects()
const revision=engine.editor.commands.getRevision();
const receipt=engine.editor.commands.execute([
  {type:"rename",id:actorId,name:"Vehicle_Root"},
  {type:"position",id:actorId,value:[10,0,2]}
],revision);
// receipt: { changed, revision: "decimal uint64", operationsApplied, operation }
```

The existing Qt Undo/Redo actions undo the whole batch as one checkpoint.

## engine.editor.materials (public C++ v1)

`IEditorMaterialsApi::getAssigned(uint64)` reads the authored material
component for an existing actor. The built-in Details Material Picker
now reads the same public material service as
`engine.editor.materials.getAssigned("17")` in the V8 console.
The return value is a VFS YMAT reference or an empty string.

Native writes use `engine.editor.commands.assign_material` after the
Material Picker's existing project/shared-material availability checks.
Script material writes remain denied pending finer-grained resource ACL.

YMAT editing, material graph transactions and multi-material library writes
are *not* yet covered by this API.

## engine.editor.runtime (public C++ v1)

`IEditorRuntimeDataApi::listProviders()` delegates to existing
`inspect_engine_providers()` and returns real module-loader
provider resolution/ABI validation for Physics, Rendering, Audio,
Vehicle and other engine capabilities. The native Engine Providers panel
now obtains this via the registered service, not its own loader call.

`engine.editor.runtime.listProviders()` returns **sanitized** V8 metadata:
capability, requestedProvider, provider, version, ABI, availability,
external flag. Absolute module paths and loader error strings are not
exported to scripts.

Important distinction: the inspector reports provider negotiation
of a fresh Module resolution, NOT the currently active renderer device
or GPU timing. Those require separate live-instance telemetry APIs.

## Contracts and TS bindings

`schemas/engine_api_script_contracts.json` remains the Stage 7 declarative
source for the C++ bridge method inventory and generated TypeScript types
in `sdk/types/northstar-engine-api.generated.d.ts`. New declarations cover
EditorCommandOperation, EditorCommandBatchReceipt, runtime provider
diagnostics and the public material methods. Generation and `--check`
are tested.

**Full generation from C++ Reflection is NOT yet implemented.** The
special V8 command/scene methods are intentionally hand-reviewed
because arbitrary native reflection must not automatically grant mutation.

## Tests / QA

- Full Qt Editor / Player *prior build*: PASS before a concurrent process
  locked `AssetManager.dll`.
- Concurrent processes held the DLL, so a subsequent whole-graph Ninja
  rebuild was blocked by Windows `Permission denied`. No process was killed.
- Experimental QA executable initially crashed 0xC0000005 because some
  `QtEditorWindow` TUs had been compiled against a previous class layout.
  Recompiling **all 26** Qt Editor TU object files from one header snapshot
  and relinking an isolated QA executable removed the crash.
- `northstarcpp_editor_qt_commands_qa.exe --editor-script-console-smoke`:
  PASS, exit 0, real V8 + scoped ACL + batch rename/position + stale-revision
  rejection + invalid-second-operation full rollback + no-op
  checkpoint suppression + Undo/Redo and provider/material queries.
- `northstarcpp_editor_qt_commands_qa.exe --smoke`:
  PASS, exit 0.
- Normal development Editor EXE was subsequently relinked (no running
  instance held it). Current `ctest` targeted Qt Editor Script Console,
  Qt Authoring, VFS sessions, NSP verification, Scripting ABI: **5/5 PASS**.
- Isolated Engine API / generator regression tests: **7/7 PASS**.

## Remaining P0/P1 scope

1. A general `EditorCommands` component-field operation layer backed
   by `IComponentReflection`, with schema/version checks, real
   per-property ACL and batched field edits. Legacy Details editing
   and many native gizmo tools still use `editScene`/History.
2. Full revision coverage / state fencing for every legacy mutation path,
   including content path relinks, material authoring and direct plugin
   changes. Current coverage includes normal editScene, Undo/Redo,
   scene open and completed gizmo drags.
3. `engine.editor.vehicles` dedicated domain API for authoring
   vehicle occupants, seats, damage, physics and traffic parameters.
   Current Stage 7 exposes vehicle provider diagnostics only.
4. Live runtime telemetry (GPU frame timing, Jolt contacts/counters,
   animation graph state, audio channels) from active instances,
   not just provider resolution.
5. C++ Reflection-driven binding generator (types, effects, capabilities,
   serialization, enforcement). Manual JSON manifests are not
   authoritative enough for full-scale API evolution.
6. External DLL/SO lifetime pinning, hot-unload barriers and cancellation
   of untrusted native callbacks.

No production deployment is claimed without cold-start package QA.
