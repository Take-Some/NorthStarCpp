# NorthStarCpp — Editor Commands / Component Field Transactions (Stage 8)

Date: 2026-11-19
Status: implemented in local NorthStarCpp development workspace. No commit/push or production dist deployment.

## Scope and source of truth

Extends the existing Stage 7 `engine.editor.commands` contract. Uses the
**existing** C++ `scene_component_registry.hpp` and its
`SceneComponentSchemaInfo::editor_fields`, `read_scene_component_field`,
`write_scene_component_field` and `validate_scene_component_blob`.
No duplicate schema database, JSON component serialization, or native
plugin callbacks are exposed to V8.

Public files:
- `modules/api/include/northstarcpp/editor_commands_api.hpp`:
  `EditorCommandKind::set_component_field`, `component_type`,
  `component_version`, `field_label` and typed `field_value` variant
  (`std::uint32_t` or `float`).
- `modules/editor/qt_editor_window_commands.cpp`: atomic executor.
- `modules/editor/qt_editor_window.cpp`: native Details typed editor
  uses Engine Commands (both individual and multiselection).
- `modules/editor/qt_editor_script_console.cpp/.hpp`:
  explicit actor/type/field permission controls and V8 dispatcher.
- `schemas/engine_api_script_contracts.json` and generated
  `sdk/types/northstar-engine-api.generated.d.ts`:
  typed `componentField` operation.

## Transaction execution

1. Require a nonzero stable scene object ID that exists.
2. If supplied, match `expected_revision` against the live Editor
   revision. V8 requires a nonzero observed revision.
3. Require a registered schema and a component version within its
   registered min/max range; the component record's version must match
   the requested version exactly.
4. Require exactly one Reflection field with the requested exact label.
   Unknown/unregistered/ambiguous fields are rejected.
5. Require scalar kind match (UInt32 or Float32) and finite Float32
   input. Enforce the input bounds in the V8 adapter.
6. Find exactly one matching component for the entity. Duplicate
   components of the same type are ambiguous and denied.
7. Read the old value safely from the current payload; write only
   the 4-byte scalar at the reflected offset, preserving ALL other
   bytes. Run the registered provider's component validator.
8. Apply the batch on a detached scene copy. The engine validates the
   final scene; if any operation fails, NOTHING is committed to
   live Scene or Undo history.
9. A successful changed batch creates one existing History Undo step
   and increments authoring revision. A no-op field edit does neither.
   Undo/Redo and legacy authoring remain supported.

The native Details inspector now sends **only touched typed fields** to
the command service. For a single selected component, this happens only
when the edited bytes can be explained entirely by those registered
fields; manual raw-hex changes and opaque component create/delete remain
on the legacy path. For multiple selected actors, typed fields are
batched into one authoring transaction, retaining untouched fields,
unknown bytes, version checks and a single Undo.

## Explicit Script Console permission

In addition to `Allow editor metadata reads` and
`Allow commands on one scene object`, the console has a separate
default-disabled `Allow one component field` checkbox and two exact
resource inputs: component type ID and reflection field label.

A script can write one allowed (entity, component type, field label)
tuple only, and must provide the matching component schema version.
Changing ANY grant or allowlist recreates the isolated V8 context.
No files, material/library entries, arbitrary bytes or other actor
components are exposed through this grant. This is a trusted Editor
host capability, NOT an OS sandbox against arbitrary native C++ code.

Example with explicit grants for stable entity 17, type
`com.example.simulation` and field `Health`:

```javascript
const revision = engine.editor.commands.getRevision();
const receipt = engine.editor.commands.execute([
  {
    type: "componentField",
    id: "17",
    componentType: "com.example.simulation",
    componentVersion: 1,
    field: "Health",
    valueKind: "float32",
    value: 100.0
  }
], revision);
```

The chosen type and field must actually be registered in the component
schema; the example is **illustrative**, not a claim that this specific
component is installed. The typed method still uses a single
`EditorCommandBatch` and the editor's normal Undo/Redo.

## Tests / evidence

- Targeted Qt Editor C++/V8 component authoring and Script Console:
  `ctest --test-dir out/build -R
  '^(northstarcpp_editor_script_console|northstarcpp_qt_editor_authoring)$'`
  **2/2 PASS** after the final link.
- Existing NSP Verification, Scripting ABI and VFS Sessions:
  **3/3 PASS** in the same final targeted run.
- Standalone Engine API/QtCore tests and binding-generation
  drift checks: **7/7 PASS**.
- Component integration smoke constructs a real registered schema with
  `Count: UInt32 @0`, `Gain: Float32 @4`, plus unknown trailing bytes.
  It verifies two-op atomic edit; unknown-byte preservation; invalid
  later operation rollback; no-op history suppression; Undo/Redo;
  V8 denial without component grant; allowed single-field write;
  denial for a different field; revocation; Undo after V8 write.
- Recent Qt Editor structured logs include
  `capability=editor.component.field.write granted=true/false`,
  actual V8 provider script execution PASS, and startup summary READY.
- Qt Editor object files were consistently compiled and development EXE
  linked. **Whole-graph Ninja rebuild was blocked by Windows
  `AssetManager.dll` sharing/Permission denied** because another QA
  process holds the library; no process was killed or running DLL
  replaced. This is not equivalent to a clean production rebuild.
- During the whole-graph attempt, a separate legacy C++17 compile
  error in viewport_draw.cpp was corrected by replacing
  `unordered_map::contains()` (C++20 only) with an equivalent
  `find() != end()` expression.

## Explicit limitations / next stage

- General native authoring clients are currently trusted through the
  Editor `EngineApiRegistry` scope. Fine-grained actor/type/field ACL
  enforcement has been implemented at the V8 bridge boundary but is
  **not** a global unforgeable native plugin principal/capability system.
- Scalar Reflection fields (UInt32, Float32) are supported; arrays,
  strings, enums, nested JSON, resource references, property dependency
  validation and dynamic plugin component serializers remain future work.
- The remaining legacy raw-binary/component creation/removal path is not
  part of Editor Commands. It still uses the legacy editor Undo model.
- The GPU gizmo still updates live preview at pointer rate and commits
  with its existing History mechanism on drag release. Migrating that
  release boundary requires preserving interactive preview semantics.
- Dedicated `engine.editor.vehicles` component and property authoring
  through the same executor remains to be implemented.
- Binding generation uses declarative JSON plus reviewed C++ V8 adapters;
  full generation directly from Reflection is still pending.
- Real DLL/SO loader pinning and cancel-safe untrusted native callbacks
  remain a separate native execution security problem.
