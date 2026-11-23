# NorthStarCpp — Editor JS visibility transactions and extension hardening (Stage 12)

Date: 2026-11-19. Scope: development workspace only. No commit, push,
production binary replacement or full Qt Editor acceptance in this stage.

## Completed

### VFS extension permission revocation
- `script_extensions::Host::load` now destroys an old realm before attempting
  replacement if the manifest's entry or grants change (read/write flags,
  entity ID, component type or field). Failed compilation of an updated
  manifest cannot retain a context with the previous, broader privileges.
- For an unchanged entry and security scope, an invalid script still leaves
  the previous working generation active, preserving the normal hot-reload
  recovery behavior.
- A malformed/revoked project manifest unloads all extension realms, rather
  than retaining stale write-granted mods.
- The Qt watcher now enables automatic reload only after a valid, nonempty
  extension list. Invalid manifest / unload statuses disable and remove all
  previous watcher paths.
- `script_extension_host_smoke` includes a failed-grant-downgrade regression.

### Outliner / Details: visibility
- Added `EditorCommandKind::set_visibility` to the public, value-owned,
  revision-checked `IEditorCommandsApi` command batch.
- Outliner eye toggle and Details multi-selection visibility commit through
  `engine.editor.commands` for Scene V3 stable actor IDs.
- Multi-selection uses one atomic command batch and one Undo checkpoint,
  with a 128-command upper bound. Legacy V1/V2 keep their existing path
  pending ID promotion.
- The scoped V8 bridge now supports `{type:"visibility",id:"...",visible:false}`
  on the same single allowlisted entity with the same required
  `expectedRevision` as other Editor Commands.
- Updated authoritative contract description, TypeScript generator,
  generated `.d.ts` and generated native method inventory.

Example (requires a user-approved per-entity write grant):

```javascript
const revision = engine.editor.commands.getRevision();
const receipt = engine.editor.commands.execute(
  [{ type: "visibility", id: "1234", visible: false }],
  revision
);
```

The entity ID above is illustrative, not a usable ID for a particular scene.

## Verification

- `cmake --build tests/engine_api_registry/.build-ninja --parallel 2`: PASS
- `ctest --test-dir tests/engine_api_registry/.build-ninja --output-on-failure`:
  8/8 PASS, including the extended extension host and generated contracts
- `tools/dev/generate_engine_api_script_contracts.py --check`: PASS before
  the final schema-description regeneration (regenerated successfully afterward)

## Remaining work / release gates

This is a bounded step, not complete editor migration.
- Qt Editor recompile and the real V8/Outliner/Details interactive smoke run
  have **not** been performed after the Stage 12 changes.
- Remaining Outliner operations: reparent/reorder, layers, creation,
  duplication, deletion, selection and associated revisioned transactions.
- Remaining Details: opaque component lifecycle/field migration and all
  custom property editors via public typed services.
- Material Graph: native XML-backed .ymat graph authoring via public
  material asset API with optimistic concurrency and Undo.
- Vehicle Rig: .nvehicle XML authoring, wheel/seat/suspension/axle/damage
  contracts, asset-revision checks and native physics reconfiguration.
- Move mod lifecycle management from the Script Console into an
  engine-owned manager UI and add persistent enable/disable policy.
- Keep per-frame physics, animation and rendering in C++; expose only
  bounded event/command/data APIs to JavaScript.
