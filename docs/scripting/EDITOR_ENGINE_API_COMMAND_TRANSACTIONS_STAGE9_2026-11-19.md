# NorthStarCpp — Editor Engine API Stage 9

Date: 2026-11-19. Status: integrated local development source and QA build.
No commit, push, or replacement of production dist.

## Goal

Converge native Qt Editor tools and trusted Editor V8 scripts on versioned,
typed, atomic Engine API operations. Preserve smooth GPU gizmo preview while
committing changes once; retain unknown ECS binary components losslessly.
Keep native DLL execution privileges explicit and ensure loader residency.

## Gizmo: one command transaction per drag

Source: `engine/northstarcpp/modules/editor/qt_editor_window_workspace_signals.cpp`.

- Pointer delta continues updating the live preview in the GPU viewport.
  Inspector refresh remains throttled (~30 Hz).
- On `gizmoDragFinished`, capture the final actor transform, restore the
  scene snapshot from drag start, release the preview guard, and send only
  changed position/rotation/scale through `engine.editor.commands` with
  the observed revision.
- Engine Commands owns full scene validation and the single Undo checkpoint.
- Invalid, missing or changed stable actor ID cancels commit and restores
  the original scene; no unvalidated preview is checkpointed.
- The current authoring scene must have stable v3 IDs; a real old v1/v2
  gizmo workflow deserves separate compatibility QA.

## Component lifecycle: native-only create/remove

Contract: `editor_commands_api.hpp`, `EditorCommandKind::create_component`
and `EditorCommandKind::remove_component`.

- Create accepts a value-owned `SceneComponentBlob`, checks target
  ownership (including scene-level entity 0), type, version, payload
  bound (1 MiB), provider validation and duplicate type ambiguity.
- Remove addresses an exact (entity ID, type, component version)
  triple, rejects missing, duplicate or version-mismatched records.
- A group of lifecycle and field commands is validated on a detached
  Scene snapshot. A failure in any command commits none; a changed batch
  yields one History checkpoint and one scene revision increment.
- The Qt Details Add/Remove Component actions now use Engine Commands
  for v3 scenes. Legacy v1/v2 scene promotion remains on the old path to
  preserve ID remapping. The raw-hex replacement path is still legacy.
- The Editor V8 bridge deliberately does **not** bind create/remove
  or arbitrary binary payload mutation: scoped scalar writes remain
  separately authorized by entity + schema type + field label.

## Dedicated engine.editor.vehicles v1.0

`modules/api/include/northstarcpp/editor_vehicles_api.hpp`,
`qt_editor_scene_api.cpp`, `qt_editor_window.cpp`.

- `describe(stable_id)` returns detached authored Scene Object metadata:
  name, virtual asset reference, mass in kilograms, collision flag, and
  the names of vehicle-prefixed attached components.
- `setPhysics(stable_id,mass_kg,collision,expected_revision)` delegates
  to a **two-operation atomic Editor Commands** batch using new typed
  `set_mass` and `set_collision` operations.
- Mass validation: finite, non-negative, at most 1e9 kg. The ordinary
  authoring scene validator also runs before commit.
- The V8 metadata read `engine.editor.vehicles.describe(id)` requires
  the existing Editor read grant; there is no V8 vehicle write grant in
  this stage.
- These are authored proxy properties. They do **not** claim to modify
  native wheel/seat/door/transmission values inside `VehicleRigAsset` XML,
  or query a running physics vehicle. That needs its own parsed rig
  authoring adapter, VFS asset revisions, and runtime-state API.

## Native module authorization — cooperative facade

`modules/api/include/northstarcpp/native_provider_scope.hpp`
defines `NativeProviderScope` and `NativeProviderPermissions`.

A trusted host constructs it from an approved module manifest, an
`EngineApiRegistry` and a **real loader-owned residency token**.
It provides limited `resolve<T>()`, explicitly allowlisted
`publish<T>()` with fixed provider identity/context, and `revoke()`.
Service publication passes its residency token into existing registry
`publishOwned`. Registry aliases keep a DLL pinned while any resolved
native service is alive. Scope revocation removes owned registrations;
no third-party code needs to receive a mutable root registry.

This is a **cooperative security boundary, not an OS sandbox**.
A malicious DLL executing arbitrary machine instructions in-process
can bypass a C++ wrapper. The facade is implemented/tested but is NOT
yet wired into every external plugin loader or the native C ABI.
Further work: signed/approved manifests, trusted issuance, per-method
capability tokens, loader-attested residency, quiescence and cancellation
barriers, real DLL/SO unload/reload QA, or out-of-process isolation for
untrusted native code.

## QA

- Full consistent recompilation of 26 Qt Editor C++ translation units,
  with no mixed object layout: PASS.
- Isolated link `northstarcpp_editor_qt_stage9_qa.exe`: PASS.
- `--smoke` (native authoring): PASS, exit 0.
  Tests gizmo snapping + Undo/Redo, new component lifecycle + opaque
  byte preservation, and vehicle mass/collision authoring + stale
  revision + Undo.
- `--editor-script-console-smoke`: PASS, exit 0.
  Tests real V8 and vehicle metadata read through Engine API.
- Isolated Engine API and generator suite: 7/7 PASS, including
  native scope grants/revocation and binding metadata serialization.
- Other integration CTests: NSP Verify, Scripting ABI and Editor VFS
  Sessions: 3/3 PASS.
- Whole-graph Ninja was blocked by another live process holding
  `AssetManager.dll` (Windows Permission denied). A separate recently
  introduced malformed viewport weapon sprite branch was corrected
  after exposing a compiler error.
- Normal `northstarcpp_editor_qt.exe` remains running and was NOT
  overwritten. QA used a separate executable. No clean production
  rebuild or packaged editor QA is claimed.

## Next gaps

1. Component opaque payload replacement/create/remove for plugin-backed
   V8 needs field/resource-scoped policy plus typed serialization and
   schema migrations. The existing raw hex UI remains explicit.
2. Native wheel, seat, door, axle, drivetrain, steering, suspension,
   traffic and damage XML authoring via revisioned VFS transactions.
3. Route remaining Details Properties edits and custom preview commit
   paths to Editor Commands; validate edge cases for legacy scenes and
   concurrent editing.
4. Integrate `NativeProviderScope` into actual module loader issuance
   and hot-unload, with capability audit and dynamic library lifetime tests.
5. Build clean production package after dependent processes release
   AssetManager.dll and complete cross-provider rendering/physics QA.
