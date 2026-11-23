# NorthStarCpp — Workspace Navigation and Ownership

Updated: 2026-11-20  
Status: navigation contract (no source relocation).

## Purpose

This is the short entry point for finding the **owner** of any engine feature.
The authoritative records remain [Repository Architecture](ARCHITECTURE.md)
and `architecture/module_catalog.json`. Avoid maintaining a second module list.

## Reference study: GTA V source tree (directory structure only)

Local reference inspected: `C:\Games\gta v source code\GTAV Source`.

- `src/dev_ng/game/` separates game-level systems (animation, camera, physics,
  rendering, streaming, vehicles, weapons, UI and more).
- `src/dev_ng/rage/` contains shared lower-level framework/libraries.
- `src/dev_ng/tools/` and `tools_ng/` separate development utilities from the runtime.
- `script/dev_ng/` has distinct script authoring areas (`shared`,
  `singleplayer`, `multiplayer`).
- `src/dev_ng/projgen/` and the build scripts keep project generation explicit.

These observations are **organization patterns only**. Do not copy,
compile, vendor or publish GTA V proprietary code, assets or internal tools.

## Find a feature in NorthStarCpp

| Question | Canonical location | Single source of truth |
| --- | --- | --- |
| Where is a public C/C++ engine capability defined? | `engine/northstarcpp/modules/api/include/northstarcpp/` | Versioned API header |
| Who owns the feature and which target builds it? | `architecture/module_catalog.json` | Module owner/target entry |
| Where is runtime dispatch/lifecycle? | `engine/northstarcpp/modules/host/` | Host service contract |
| Where is a concrete renderer or physics backend? | `engine/northstarcpp/modules/render/<provider>/`, `physics/<provider>/` | Provider implementation and registration |
| Where are platform/editor and gameplay entry points? | `engine/northstarcpp/modules/editor/`, `project_manager/`, `viewport/` | Owning application target |
| Where are engine resources? | `engine/northstarcpp/resources/` | Engine resource pipeline |
| Where are third-party libraries? | `sdk/vendor/` | Upstream project/version/license |
| Where are authored scenes/scripts/assets? | `Projects/<project>/assets/` and scene files | Project content manifest |
| Where are the build rules? | `CMakeLists.txt`, `engine/northstarcpp/CMakeLists.txt`, `tools/cmake/` | CMake target/provider registry |
| Where are tools and tests? | `tools/`, `tests/` | Explicit launch scripts / CTest registration |
| What is the current validated status? | `docs/CURRENT_STATUS.md`, `docs/CAPABILITIES.md` | QA/capability evidence |

For project script source, use `Projects/<project>/assets/scripts/`. The
runtime virtual path `scripts/` is not another physical source tree.

## Ownership rules

1. **One implementation owner** per responsibility. Register it in the
   existing module catalog; do not create duplicate registries.
2. **Application and gameplay depend on public services**, not directly on
   Jolt, Flecs, D3D12, Vulkan, V8 or Qt-specific engine internals.
3. **Provider-specific code remains behind its capability adapter**.
   Renderer backends may use their native GPU APIs internally, and the
   physics provider may use Jolt internally.
4. **Cross-system spatial/mathematical behavior** belongs to the canonical
   core math contract, not ad hoc copies in animation, camera and vehicle.
5. **Tests own verification, not gameplay implementations**; fixtures belong
   next to related tests or under `tests/fixtures/`.
6. **Generated and temporary artifacts** belong in `out/` or separate QA
   output, not beside authored sources. Do not automatically delete historical
   backups, user files or build products.
7. Every relocation must update all CMake source paths, runtime and VFS paths,
   Python/JS imports, automation, test fixtures, docs and packaging references
   in the *same reviewable change*.

## Open the workspace

Open `NorthStarCpp.code-workspace` in VS Code to navigate the existing
repository by purpose. Its logical folders do not move or duplicate files.

For a read-only live layout inventory from the repository root:

```powershell
python tools/workspace_audit.py
python tools/workspace_audit.py --json
python tools/workspace_audit.py --module physics_jolt
python tools/verify_architecture.py --json
```

The audit reports dense directories and uncataloged module folders.
**It does not modify files and does not assert that equal filename prefixes
mean duplicate implementations.**

## Refactoring strategy

- **P0 (safe, implemented here):** navigation, canonical owner map and
  read-only audit. Keep current source paths and CMake intact.
- **P1 (in progress):** the first physical moves are documented in
  [Wave 1](WORKSPACE_MIGRATION_WAVE1_2026-11-20.md) and
  [Wave 2](WORKSPACE_MIGRATION_WAVE2_2026-11-20.md).
  Further groupings of flat `tests/` and `tools/` require a reference
  graph, CMake/CTest updates and a complete validation gate. Preserve
  documented command entry points or introduce compatibility shims.
- **P2:** decompose the very large `modules/editor/` folder into
  `content_browser`, `viewport`, `inspector`, `materials`,
  `runtime_bridge`, and `platform` components, subject to actual target
  boundaries and dependency analysis.
- **P3:** add enforceable architecture/ownership gates to CI for genuinely
  identified duplicate services, forbidden provider bypasses and orphan
  targets. Do not reject valid adapters for their intentional dependencies.

Do not re-run historical `tools/organize_engine_layout.py --apply`:
its one-time migration has already been completed; see
[Canonical Source Layout](ENGINE_LAYOUT.md).

## Acceptance gate for future physical moves

Baseline Git status first. Preserve unrelated edits. Use bounded moves
with an explicit mapping and rollback plan, then run:

```powershell
python tools/verify_architecture.py --json
cmake --preset release
cmake --build --preset release
ctest --test-dir out/build --output-on-failure
```

A navigation-only change is not a claim of full build or production readiness.
