# NorthStarCpp — Documentation Consolidation (2026-11-19)

## Audit

Current feature state is maintained in [CAPABILITIES.md](../CAPABILITIES.md), generated from [capability_registry.json](../../architecture/capability_registry.json). The module ownership table is generated from [module_catalog.json](../../architecture/module_catalog.json). CMake and public ABI headers remain the authority for build targets and ABI versions.

The initial audit found 297 Markdown files in docs, 359 in the repository audit scope, no exact duplicate active documents, no unexpected duplicate long paragraphs and no broken links. Static provider/status tables in README and MODULES were consolidated, CURRENT_STATUS now owns release risks only, and architecture/distribution documentation was updated. Historical reports remain intact.

## Recovery files

The read-only inventory found 1,212 first-party backups totaling 29,250,528 bytes: five extra exact backup copies, three backups identical to active files, and none with missing active originals. Source: `out/qa/documentation/duplication_inventory.json`. The workspace policy does not permit deletion, and snapshots may contain unique recoverable changes; none were deleted or moved.

## Verification

```powershell
python tools/capability_registry.py --check
python tools/docs_audit.py --check
python tools/verify_architecture.py --json
python tools/docs_duplication_inventory.py --check
```

These checks validate metadata, source paths, links and structure, not full runtime production acceptance. See [Current Status](../CURRENT_STATUS.md).
