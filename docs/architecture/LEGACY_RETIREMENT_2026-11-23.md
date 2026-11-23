# NorthStarCpp legacy retirement — 2026-11-23

## Scope and safety

The working tree contained 1,756 unrelated pre-existing changes at the start of this operation. No reset, checkout, force-clean, commit or push was performed. The workspace connector allows writes but **forbids file deletion**; physical source removal is explicitly deferred. A migration backup of every edited file was written to `out/legacy-retirement-backups/20261123-193122`.

## Completed: optional Bullet provider retired

- CMake no longer defines, builds, registers, tests or installs Bullet.
- The provider catalog lists Jolt as the supported physics implementation.
- Win32 project manager no longer advertises Bullet; Qt project manager no longer expects a second physics provider DLL.
- Development and distribution CLIs accept Jolt, not Bullet.
- Release verification and third-party license notices no longer require Bullet.
- A static CTest guard `northstarcpp_retired_provider_liveness` checks for reintroduction of retired build references.

Historical Bullet source and historical migration scripts remain on disk. They are **not** part of current CMake targets; remove them only after source deletion is authorized and all profiles/assets are verified.

## Source liveness audit

Command:

```powershell
python tools/dev/source_liveness_audit.py --fail-on-retired-build --out out/source_liveness_audit_20261123.json
```

From the freshly reconfigured `out/build/compile_commands.json`:

| Classification | Sources |
| --- | ---: |
| Compiled by current preset | 323 |
| Declared conditionally in CMake | 18 |
| Retired provider source | 1 |
| Manual review candidates | 1,140 |
| Total native C/C++ source files | 1,482 |

Candidate distribution: `core` 1,128; `network` 1; `project_manager` 2; `ui/cef` 9. These are *not* confirmed dead files. The current compile database covers one Windows Debug configuration; archive utilities, platform targets, ABI compatibility, standalone tooling and generated variants may use different paths. The audit never deletes files.

## Acceptance

- `cmake --preset debug`: PASS.
- `python tools/verify_architecture.py --json`: PASS; 25 modules, 29 targets.
- `ctest --test-dir out/build -R "northstarcpp_(architecture_layout|retired_provider_liveness)$" --output-on-failure`: 2/2 PASS.
- `python -m unittest tests.test_game_dist -v`: 16 run, 15 PASS, 1 Windows symlink permission skip.
- Full `northstarcpp_project_manager` rebuild: NOT verified. Build attempts exceeded execution time; do not claim a compile or runtime acceptance.

## Next destructive cleanup gate

Before physically deleting any candidate: check its imports and symbol references in all build presets, tool manifests and VFS runtime use; ensure no engine test or project stores its provider identifier; then remove the source and its manifest entries together. Run clean Debug and Release builds, Jolt/renderer smoke tests, Qt project launch tests and full asset-cooker tests; confirm no new missing symbols or missing assets. Preserve a recoverable Git checkpoint.

No performance improvement is claimed. The work removes inactive dependencies and lowers maintenance surface; runtime gains require separate profiling.
