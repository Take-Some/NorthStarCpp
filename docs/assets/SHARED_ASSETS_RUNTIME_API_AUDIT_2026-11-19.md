# NorthStarCpp — audit of sharedAssets runtime relationships (2026-11-19)

Scope: `engine/northstarcpp/resources/sharedAssets`. This is local development work; no commit, push or production dist replacement.

## Applied refactoring

- `api/character/services.js`: one `composeCharacterProfile` helper replaces duplicated profile merging in CharacterService and PlayerService. Per-instance states, locomotion and tuning are preserved; resources still come from the authoritative character profile.
- `api/assets/assets.js`: `Assets.weaponAnimations(kind)` caches immutable descriptors per V8 context instead of rebuilding a name index on each call.
- `modules/editor/qt_asset_preview_dialog.cpp`: selected YTD/YDD elements load through `EditorVfsSessionManager` and `AssetStore::load_texture/load_drawable`, replacing a separate full-dictionary disk-read/parse/select path. The remaining specialized preview paths are out of scope.
- `tests/asset_single_source_audit.py` checks the actual shared VFS lease and prevents reintroducing that direct-read path instead of requiring redundant mounts in every Qt consumer.
- `tests/character_manifest_sdk_smoke.cjs` now asserts the intended `animationReady=false` contract and rejection when configuring an enabled Player, plus weapon descriptor cache identity.
- New `tools/dev/audit_shared_asset_graph.py` and `tests/test_shared_asset_graph_audit.py`: read-only path/dependency QA and four synthetic negative regressions.
- Archived 19 scattered `.bak-*` (448,281 bytes) with SHA-256 at `.northstarcpp/backups/sharedAssets-api-audit-20261119/`. Edited-source backups are at `.northstarcpp/backups/sharedAssets-api-refactor-20261119/`.

The generated `api/northstar/bootstrap.js` is built from `api/manifest.json`; `compose_northstar_bootstrap.py --verify` passed. No separate hand-maintained JS bootstrap is introduced.

## Verified dependency coverage

| Check | Result |
|---|---:|
| SDK modules / character profiles | 48 / 3 |
| Animation libraries / includes / clip references | 5 / 4 / 53 |
| Character state bindings | 33 |
| Prefabs / entity references | 9 / 20 |
| UI XML v3 / vehicle rigs | 13 / 1 |
| YCD containers | 37 |
| Codec-6 YCD BLAKE3 verified | 33 |
| Legacy codec-5 YCD decoded and size checked | 4 |
| NSP-eligible assets | 339 |

Graph auditor: **zero hard errors**. One remaining ownership warning: 7 shared NUI are identical to KaylaNightCity project overlay files, and 6 of them have 24 references to shaders/textures available only inside KaylaNightCity. These UI resources are not standalone shared content; leave them in place until other-project and external-mod dependencies are audited. Native `ui_xml_codec` intentionally translates the persisted NUI XML v3 to the JS UI service's JSON descriptor.

## Tests and limitations

- Node tests for character catalogs/configuration, switching, generic prefab, SDK modularity, player and weapon: PASS.
- Graph-auditor regression tests: **4/4 PASS**.
- CTest: weapon accessories, reload, stats and single-VFS architecture: **4/4 PASS** (after correcting the Qt preview path and outdated assertions).
- Changed `qt_asset_preview_dialog.cpp` translation unit compiled successfully via Ninja. Dependency builds updated development outputs in `out/build`, including AssetManager.dll; no production editor EXE was replaced.
- Private test package: `out/qa/sharedAssets_api_audit_20261119.nsp`, **339 files, 359,055,164 bytes**, full packaging/CRC verification PASS. Contains local licensed content: do not distribute.
- No full clean Qt Editor/Player rebuild, D3D12/Vulkan visual acceptance, or FPS/frame-time benchmark was run. No performance improvement is claimed numerically.

## Re-run

```powershell
python tools/dev/audit_shared_asset_graph.py --report out/qa/shared_asset_graph_20261119.json
python -m unittest discover -s tests -p test_shared_asset_graph_audit.py -v
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
node tests/character_manifest_sdk_smoke.cjs
node tests/engine_api_modularity_smoke.cjs
python tests/asset_single_source_audit.py .
python tools/pack_nsp.py --verify out/qa/sharedAssets_api_audit_20261119.nsp
```
