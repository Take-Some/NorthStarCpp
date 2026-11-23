# NorthStarCpp — Editor JavaScript Extension Host, Stage 11

Date: 2026-11-19. Status: development workspace integrated with isolated
Qt/V8 QA; no commit/push, clean production build or packaged dist replacement.

## Architecture

Engine Core (C++ / ECS / VFS) -> EngineApiRegistry + Reflection +
Editor Commands -> permissioned ScriptRuntime per extension ->
project mod JavaScript. Qt remains the native UI host and owns the
Editor authoring event loop; each extension has its own persistent V8
runtime on the existing dedicated Editor Script worker.

The new reusable `script_extensions::Host` in
`modules/api/include/northstarcpp/script_extension_host.hpp` is not
tied to Qt. It receives a VFS source reader and trusted API binder;
it does not open OS files, take a native `Scene*`, or expose arbitrary
Editor/Player provider pointers. The Qt integration is presently in
`qt_editor_script_console.cpp/.hpp`; project root changes and authoring
events are dispatched from `QtEditorWindow`.

## Manifest and VFS layout

Place `assets/scripts/extensions/index.json` in a project:

```json
{
  "schema": "northstar.editor.extensions.v1",
  "extensions": [
    {
      "id": "project_inspector",
      "version": "1.0.0",
      "entry": "scripts/extensions/project_inspector/main.js",
      "permissions": ["editor.read"]
    }
  ]
}
```

The path is resolved through the mounted project `AssetStore`; this
allows loose files and project NSP mounts. Scripts must remain beneath
`scripts/extensions/<id>/`, use a safe ASCII virtual path, and have a
`.js` or `.mjs` extension. A manifest is never directly evaluated as
JavaScript. The maximum index size is 64 KiB; maximum 16 extensions,
512 KiB of source per module and a 32 MiB maximum heap per V8 context.

Example runnable assets:
`sdk/examples/editor-extension-project/assets/scripts/extensions/`.
They demonstrate `engine.on`, scene-query pagination and the
engine's own method discovery, without writing binary components.

## Lifecycle / hot reload

1. Opening a scene sets the project VFS root without executing arbitrary
   project mods. In **View > Editor Script Console** the user explicitly
   clicks **Load / Reload Project Extensions**.
2. The host parses the manifest on the dedicated script worker, validates
   IDs/paths/capabilities and constructs an isolated runtime per extension.
   Each runtime binds only approved `engine.*` methods and then
   evaluates its own VFS JavaScript source.
3. After successful installation, the runtime receives
   `northstar.extension.loaded` with its ID/version/generation.
   Event handlers registered with `engine.on` stay inside that realm.
4. Native Editor Commands emit `northstar.editor.scene.changed` with
   authoring revision and operation count. Opening/saving a scene emits
   `northstar.editor.scene.opened` / `.saved` with scene metadata.
5. On reload, the host creates and evaluates a **new** runtime before
   replacing the old one. If source evaluation fails, the previous
   working generation stays installed. Byte-identical source with an
   unchanged version and grant does not reinitialize the extension.
6. Qt `QFileSystemWatcher` uses debouncing to reload changed loose
   script and manifest files; manual reload also works for NSP assets.
   An explicit unload/revocation disables watcher-triggered reload,
   including already queued notifications.
7. **Unload Extensions**, project changes, permission revocation and
   Editor teardown dispose all extension runtimes on their worker.
   The unloading callback event is `northstar.extension.unloading`.

The Editor and Player remain separate V8 permission contexts. No
claim is made that project extensions now automatically load in Player.

## Capability policy

Execution is opt-in. Default manifest permissions must be an explicit
array; the host supports `editor.read`, `editor.entity.write` and
`editor.component.write` only.

The read permission requires the user's existing **Allow editor
metadata reads** grant. An extension requesting entity authoring also
requires **Allow commands on one scene object**, a valid stable ID,
the separate **Allow scoped writes by extensions** checkbox, **and**
an exact **Approved mod ID for writes**. The manifest ID must match.
Component writes additionally require the explicit component-type
and field-name grants and still pass registered Reflection/version
validation. All writes use the existing atomic Editor Commands and Undo.

No manifest can install an arbitrary native binding, access host
filesystem handles, publish a DLL, authorize a second entity, or bypass
the V8 resource-scoped checks. Changing a grant or its target unloads
old runtime realms, and a subsequent explicit Load is required to
apply the new scope.

**Security limitation:** these are API-boundary permissions, not an OS
sandbox for malicious native DLLs, not a guarantee against every V8
provider exploit, and not a persistence-based mod approval database.
For untrusted native code, out-of-process isolation remains necessary.

## Tested

- `tests/script_extension_host_smoke.cpp`: independent V8-like runtime
  stub verifies isolated contexts, source/version changes, no-op reload,
  failure preserving working generation, event-handler failure isolation,
  path traversal/cross-extension rejection, entity-grant scope changes,
  unload and bounded event payloads.
- CTest Engine API / generator suite: **8/8 PASS**.
- Real Qt Editor V8 `--editor-script-console-smoke`: PASS, exit 0;
  uses an actual temporary project VFS manifest and script. Confirms
  no read grant -> denied, explicit read grant -> load, changed source ->
  reload, invalid source -> previous generation retained, recovery ->
  reload, requests for write denied without separate extension approval,
  wrong extension ID denied, exact mod ID + stable actor grant ->
  successful Engine Commands edit and Undo, revoke -> unload, stale
  watcher signals cannot silently restart.
- Normal `--smoke` Qt authoring regression: PASS, exit 0.
- Project VFS, scripting ABI, NSP tests are separate and must be
  re-run after any production packaging. The installed Player and
  production dist were left untouched.
- The QA executable was separately linked from the development Editor
  objects to avoid overwriting a running editor/locked shared DLL.

## Still required to achieve a fully JavaScript-first editor

- Route remaining native Outliner tree mutations, Material Graph and
  Vehicle Rig XML authoring, raw component editing, and project VFS
  transactions through typed, revisioned Engine APIs.
- Add an engine-owned event service and persistent mod management UI
  independent of the Script Console; support mod enable/disable,
  dependency resolution, capability audit and version compatibility.
- Extend the same lifecycle to Player/runtime mods with runtime-specific
  capabilities and game event hooks (Editor write APIs are **never**
  automatically exposed to Player).
- Derive authorization, bindings, serialization and SDK typings from
  Reflection/IDL rather than hand-reviewed V8 adapters; add a stable
  extension C ABI with capability-scoped provider lifetime handling.
- Profile and budget per-mod CPU, V8 heap and event queue pressure;
  implement orderly unload of externally supplied native providers.
