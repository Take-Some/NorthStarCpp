# NorthStarCpp: Editor ScriptRuntime + Script Console — Stage 4

Date: 2026-11-18. Status: **implemented in local source tree; Qt Editor built and real GUI/V8 smoke passed.**

## Architecture

The Qt Editor now hosts an independent `QtEditorScriptConsole` within a
`QDockWidget`, with its own worker `QThread` and independent
`ScriptRuntime`. Player's runtime, gameplay bindings and script state are
not reused. The UI opens from **Window > Editor Script Console**
(**Ctrl+Shift+J**) and is initially hidden.

The console creates and uses `ScriptRuntime` only on the dedicated worker.
Provider options: 64 MiB heap limit, 1500ms script timeout, max 65,536 UTF-8
source bytes. The worker is joined and its ScriptRuntime destroyed on the
same worker thread when the Qt widget is destroyed. `Run` is asynchronous
from the UI perspective; the editor remains interactive. Neither
evaluated project scripts nor plugin hooks receive arbitrary filesystem or
windowing access through this new bridge.

**Security boundary:** a distinct runtime is *not* an operating-system
sandbox. Its safety depends on the loaded V8 provider enforcing timeouts,
memory limits and the explicitly registered host methods. Do not treat it
as sufficient isolation for malicious native DLLs or native host APIs.

## Permissions

- Default: editor metadata reads DENIED; only runtime-safe
  `engine.registry.listServices()` can be called.
- Explicit checkbox: **Allow editor metadata reads**.
- When enabled, the existing Engine API public bridge exposes read-only:
  `engine.editor.assets.project.count()`,
  `engine.editor.assets.shared.count()`, and
  `engine.editor.reflection.components.listSchemas()`.
- Any change to the grant constructs a fresh ScriptRuntime before the next
  script execution, removing previously registered bindings.
- Grant changes and script execution are not allowed during an in-flight run
  (the UI checkbox and controls are disabled).
- No scene/material/vehicle mutations, arbitrary C++ vtables, raw host
  pointers, project filesystem calls or provider unload operations are
  exported from this runtime.

## UI / structured data

- Multi-line editable JavaScript input, Run, Reset Context, Clear Results,
  Copy JSON and a separate metadata-read grant checkbox.
- A history of the most recent 25 runs with status, duration in microseconds,
  ScriptRuntime provider and origin `editor://script-console`.
- Successful JSON results are displayed as a property tree with scalar types
  and values, nested objects and arrays, property names, array indices and
  the origin of the returned value.
- Preview is capped at 256 KiB, 1500 nodes and 12 nested levels to prevent
  UI starvation. The full JSON response is retained for explicit Copy JSON
  up to 1 MiB; raw failure text is shown in the UI (capped at 4 KiB).
- Exceptions and provider availability problems are presented as error
  records; ScriptRuntime exceptions are not allowed to unwind into Qt.

Example console expression:

```javascript
engine.editor.reflection.components.listSchemas()
```

The checkbox must be enabled for this editor-only method.
For discovery use `engine.registry.listServices()` regardless of the grant.
The pre-existing `engine.api("namespace")` proxy remains unchanged.

## Diagnostics

`engine.script.console` uses the existing engine.logger when available.
It records:
- `phase=script.evaluate status=PASS|ERROR`
- run ID, provider, source origin, editor-read capability state
- duration_us, source_bytes, result_bytes, result_kind, result_items
- `phase=permission.change` with explicit grant status
- `phase=api.call` with public method, outcome, runtime and argument/result
  size metadata for errors and slow calls

User script source, result values, project paths and exception payloads
are **not** written to the persistent engine log by this console. The
user can inspect their result values in the dock.

Set `NORTHSTARCPP_SCRIPT_API_TRACE=1` and configure
`bootstrap.json` `logging.level=DEBUG` to include successful/fast
bridge calls. Even then, content values remain suppressed.

## Verification

- `ninja -C out/build -j 2 northstarcpp_editor_qt`: successfully compiled
  the new console widget, Qt MOC and editor executable.
- New CTest `northstarcpp_editor_script_console` runs the **actual editor**
  in Qt GUI mode: JS expression `1+2`, permission grant, reflection schema
  call, permission revocation and denied re-call. **PASS**.
- Existing `northstarcpp_qt_editor_authoring` smoke verifies the dock,
  Run button, JSON result tree and disabled default permission. **PASS**.
- Existing standalone API/TypeScript/diagnostics tests stay available.
- If no compatible ScriptRuntime is installed, the dedicated console smoke
  reports SKIP (CTest code 77) rather than claiming successful V8 execution.

## Verified real V8 audit records

The Qt smoke generated `engine.script.console` records with the selected
provider **V8** and runtime read grants:

```text
phase=script.evaluate status=PASS run=1 origin=editor_console provider=V8 editor_reads=false duration_us=159796 source_bytes=5 result_bytes=1 result_kind=number result_items=1
phase=permission.change status=PASS capability=editor.metadata.read granted=true
phase=script.evaluate status=PASS run=2 origin=editor_console provider=V8 editor_reads=true duration_us=34241 source_bytes=56 result_bytes=2 result_kind=number result_items=1
phase=permission.change status=PASS capability=editor.metadata.read granted=false
phase=script.evaluate status=PASS run=3 origin=editor_console provider=V8 editor_reads=false duration_us=30593 source_bytes=104 result_bytes=4 result_kind=boolean result_items=1
```

Those are observed values from one local smoke test, not estimates or
production runtime performance benchmarks.

## Known limitations / P0 / P1

1. Current `ScriptRuntime` provider timeout is expected to interrupt
   ordinary JS code. Uninterruptible native provider callbacks require
   stronger cancellation and potentially a process boundary; closing the
   editor waits for its in-flight worker invocation to return.
2. There is no interactive debugger (breakpoints, step, scopes), live editor
   component writes, transactional Undo/Redo, or access to external plugin
   internals in the Script Console.
3. The bridge's read-only editor grants are all-or-nothing for the
   three currently defined editor methods, rather than a per-resource ACL.
   Introduce a centrally enforced capability policy before mutations.
4. No project-file script runner or file watch hot reload is implemented.
   Scripts are manually entered. Separate trust and persistence rules would
   be required for loading arbitrary project scripts automatically.
5. External DLL/SO module residency remains separate P0 work, including
   loader-held pins, stable C ABI, unload grace periods and concurrency QA.

Only the local repository and configured development build were modified.
No commit, push or production-dist replacement.
