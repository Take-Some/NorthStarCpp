# NorthStarCpp — Thematic Documentation Layout Migration

Date: 2026-11-19. Scope: repository-owned first-party `docs/` Markdown.

## Outcome

Moved **295** Markdown documents from the flat `docs/` root into **18**
thematic directories: `ai`, `animation`, `architecture`, `assets`,
`audio`, `camera`, `editor`, `environment`, `gameplay`, `materials`,
`physics`, `release`, `rendering`, `scripting`, `ui`, `vehicles`,
`vfx` and `world`. The existing `history/` archive remains untouched.

Only five root Markdown entrypoints remain: `INDEX.md`,
`CAPABILITIES.md`, `CURRENT_STATUS.md`, `DOC_POLICY.md` and
`START_HERE.md`. The generated [Documentation Index](../INDEX.md) lists
all directories and their current contents. The
[Capability Registry](../CAPABILITIES.md) refers to updated document owners.

## Referential integrity

The migration rewrote 47 source/document files containing relative links
or repository-root documentation paths, including `README.md`, CMake,
Python QA scripts, other Markdown, and
`architecture/capability_registry.json`. A subsequent corrective move
of the 1.0 execution plan to `release/` relinked six files. The
project-local Bastion report was explicitly excluded from a misleading
same-named root-doc replacement.

`tools/docs_audit.py` now groups by **real directory**, rather than guessing
categories from filename prefixes, and rejects new unclassified root
Markdown. Historical reports were moved with their contents preserved;
no duplicate forwarding copies were created.

## Reproducibility and safety

Source snapshots and rename history:

- `out/qa/docs_organization/migration_manifest.json`: original and
  destination paths, original SHA-256 hashes, corrective move.
- `out/qa/docs_organization/backup/`: original bytes for all moved and
  rewritten files.
- `out/qa/docs_organization/correction_backups/`: bytes before corrective
  migration.

The operations were **renames, not deletes**. No unrelated project documents,
templates or third-party licenses were relocated. No commit, push, version
bump or production `dist` publication was performed.

## QA gates

```powershell
python tools/docs_organize.py --verify
python tools/capability_registry.py --check
python tools/docs_audit.py --check
python tools/verify_architecture.py --json
ctest --test-dir out/build -R "^northstarcpp_(architecture_layout|documentation_audit)$" --output-on-failure
```

On the migration checkout, 295/295 moved files existed at their planned
locations, zero unclassified root Markdown remained, and the architecture
and documentation CTest gates passed. The index and capability view were
regenerated. These are document/source integrity checks, not full engine
runtime or clean install acceptance.

## Future documentation

Place new documents directly under the corresponding `docs/<domain>/`.
After updating a capability's `owner_doc`, use
`python tools/docs_audit.py --write-index` to refresh both generated pages.
Do not repeat current feature lists in subsystem summaries; link to the
authoritative capability and module registries.
