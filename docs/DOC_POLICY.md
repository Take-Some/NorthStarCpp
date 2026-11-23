# NorthStarCpp — Documentation Policy

Updated: 2026-11-20. Maintainer scope: repository-wide documentation, not third-party source archives.

## One owner per fact

| Subject | Authoritative document | Supporting evidence |
| --- | --- | --- |
| Where to find documents | [Documentation Index](INDEX.md) | Automatically generated from Markdown files |
| **Currently supported engine features** | [Capability Registry](CAPABILITIES.md) | [capability_registry.json](../architecture/capability_registry.json): source, test, status and limitations |
| Current build and release state | [Current Status](CURRENT_STATUS.md) | Dated QA reports and source/CTest |
| Toolchain, build and launch | [Quick Start](START_HERE.md) | CMakePresets.json, launcher, CI |
| Engine boundaries / provider policy | [Architecture](architecture/ARCHITECTURE.md), [Modules](architecture/MODULES.md) | [module_catalog.json](../architecture/module_catalog.json), ABI headers and tests |
| Gameplay / Player / CharacterMotor | [Gameplay Production Gates](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md) | Earlier phase reports are historical |
| YMAT format | [XML YMAT Migration](materials/YMAT_XML_ONLY_MIGRATION_2026-11-18.md) | YMAT assets, parser and migration tests |
| Asset identity and cooking | [Asset Pipeline P1](assets/ASSET_PIPELINE_P1_FOUNDATION_2026-11-18.md) | Registry/packer tools |
| Release requirements | [1.0 Execution Plan](release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md) | Independent run-specific QA logs |

The factual capability list is maintained **only** in the machine-readable
[Capability Registry](../architecture/capability_registry.json) and generated
[capability view](CAPABILITIES.md). [Current Status](CURRENT_STATUS.md) covers
release risks rather than repeating every feature. Domain-specific documents
own detailed contracts, while the generated [index](INDEX.md) links to them.

## Current-system-first documentation

Public user/developer guidance must describe the implementation in the **checked-in source**, not an earlier engine, a reference archive, or a desired target architecture. Before editing a maintained manual, verify the source-owner path, public API names and signatures, active executable/provider selection, project asset layout and sample usage. Use [Capability Registry](CAPABILITIES.md) for implementation/evidence status. Do not claim full runtime, cross-provider or clean-release acceptance from the existence of a target or a historical PASS.

Historical engineering reports retain their original facts, but must be named, dated and linked as **historical evidence**, never used as default build commands or present-day API usage. An undated manual containing an old implementation must be revised to the current contract or explicitly scoped as compatibility/archival documentation with a direct link to the current owner.

Changes to code paths, imports or asset format require corresponding updates to maintained examples, the capability registry when status changes, and generated indexes. Check links and examples after relocating a report. Do not re-introduce authored SDK paths under `sdk/include/` when the source headers live in `engine/northstarcpp/modules/api/include/`.

## Thematic directory layout

New first-party engine documents belong in `docs/<domain>/`, not in
the root `docs/`. Root Markdown is reserved for `INDEX.md`,
`CAPABILITIES.md`, `CURRENT_STATUS.md`, `DOC_POLICY.md` and
`START_HERE.md`. Use the existing topic names shown in
[Documentation Index](INDEX.md): `rendering/`, `physics/`, `materials/`,
`animation/`, `gameplay/`, `editor/`, `scripting/`, `assets/`,
`environment/`, `vehicles/`, `audio/`, `ui/`, `world/`, `camera/`,
`vfx/`, `ai/`, `architecture/`, `release/`.

Keep project-specific README files, template guides and pre-existing
migration history in their original project/archival locations. When a
document moves, update local Markdown links, CMake/test/source references
and `architecture/capability_registry.json` together. Regenerate the
index and capability view; do not leave duplicate forwarding copies of
moved documents. `tools/docs_audit.py --check` rejects uncategorized
root documents.

## Document types

**Reference/specification:** Maintained without the date-stamped engineering history in the main body. When implementation changes, update the contract and its validation.

**Dated engineering report:** An immutable-in-meaning record of what was observed, changed, built or blocked at the stated time. Preserve measurements, test commands, code paths, dates, cautions and provenance. A green historical test is not proof about a newer checkout. Do not silently rewrite or erase historical findings.

**Project/template README:** Intended to remain useful if copied into an independent project. Identical text between an instantiated project and its reusable template is *intentional duplication* and must not be automatically removed. Migration snapshot READMEs follow the same archival exception.

## Style and evidence

- One level-one heading naming the document. Use second-level headings for content, third-level for subsections. Use relative Markdown links for local files.
- Prefer a short introductory statement of scope, date and applicability. Avoid copying long explanations of subsystems already defined elsewhere; link to their owner instead.
- Every capability entry must have one stable ID, an implementation state, a separately classified evidence level, source files, test references, owner document and limitations. Static file existence or registered CTest targets are not a PASS.
- Label every dated observation as **implemented**, **tested**, **not verified**, **known issue**, or **planned**. Tests and builds must include their target/build root, and explicitly distinguish a focused smoke test from a full clean-build/release acceptance.
- State actual units for measurements. CPU wall-time around draw submission is not GPU execution time. Do not turn a test result into an estimated FPS uplift.
- Refer to stable files and API names using source-accurate spelling. Historical paths may be quoted in historical reports but must not become the current Quick Start.
- Remove verbatim duplicate technical paragraphs only when a canonical owner exists and the original details remain available at that owner. Never replace data or old findings with unsupported assertions.
- Do not rename/move project docs or overwrite third-party licensing text to satisfy a formatting preference.
- Preserve unrelated local edits. No automated commit, push or production dist replacement.

## Audit and catalog

From repository root:

~~~powershell
python tools/capability_registry.py --write
python tools/capability_registry.py --check
python tools/docs_audit.py --write-index
python tools/docs_audit.py --check
python tools/docs_audit.py --json
~~~

The audit verifies local relative links, heading structure, registry IDs, referenced module/source/test paths, generated-page freshness and exact repeated long paragraphs. Exact repeats within project templates and migration snapshots may be legitimate. A regenerated catalog is deterministic and derived from file names and titles; do not manually keep a separate metadata list in sync.
