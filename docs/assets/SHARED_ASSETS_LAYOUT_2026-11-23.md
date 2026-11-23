# NorthStar sharedAssets — layout audit and migration (2026-11-23)

Root: `engine/northstarcpp/resources/sharedAssets/`.

Initial inventory: 687 files (~514 MiB), 17 type-based top-level directories.
The bulk is already grouped; numerous character imports and API scripts have
pre-existing local modifications which were preserved.

## Clean tracked assets relocated

| Original VFS path | New canonical VFS path |
|---|---|
| materials/weapon_pistol.ymat | materials/weapon/pistol.ymat |
| materials/weapon_rifle_mini14.ymat | materials/weapon/rifle_mini14.ymat |
| materials/weapon_shell.ymat | materials/weapon/shell.ymat |
| shaders/game_debug_lines.frag | shaders/debug/game_debug_lines.frag |
| shaders/game_debug_lines.vert | shaders/debug/game_debug_lines.vert |
| shaders/newviso_first_scene.frag | shaders/legacy/newviso_first_scene.frag |
| shaders/newviso_first_scene.vert | shaders/legacy/newviso_first_scene.vert |
| textures/sky_clouds_v2.ytd | textures/sky/sky_clouds_v2.ytd |

All 8 file SHA-256 digests are unchanged. Runtime references in
`tests/material_resources_smoke.cpp` and
`tests/editor_asset_thumbnails_smoke.cpp` were updated. The canonical lookup
in `tools/dev/refine_shared_asset_categories.py` was updated while retaining
its prior unrelated changes. Historical documentation was left intact.

Native YDD geometry may embed old YMAT paths. AssetStore now falls back
from the three old weapon material paths to their canonical locations only
when the original VFS lookup fails; project overrides remain authoritative.
Read, size and range-read legacy aliases are covered by a CTest regression.

## VFS and packaging policy

Existing `skydome`, `ui/`, `clouds/` and `timecycles/` paths were NOT moved:
many public APIs, native resources and tests refer to them. Local licensed
traffic-model imports were left in place.

`characters/tmp/` is a local import workspace. It is now excluded both from
`tools/pack_nsp.py` inventory and `tools/asset_pipeline.py` Registry scanning.
No temporary character files were moved or deleted. Private source research
remains excluded from NSP as before.

The current built-in catalog contains 481 NSP-eligible entries after the new
`sharedAssets/README.md` was added. Existing `characters/tmp` imports were
excluded, and all 8 new paths were found in the catalog.

## Repeatable verification

- `python tools/dev/shared_assets_layout.py --verify` — PASS, 8 SHA-256 checks.
- `python tests/ellie_nsp_source_exclusion_smoke.py` — PASS, including agreement
  between the two inventory scanners.
- `python -m py_compile tools/pack_nsp.py tools/asset_pipeline.py ...` — PASS.
- Production-style immutable shared NSP publish: PASS, 482 entries including
  generated Qt icon RCC; archive size 244,666,188 bytes. Registry contains
  481 active asset entries and 322 direct dependency edges.
- `northstarcpp_shared_asset_legacy_paths`,
  `northstarcpp_material_dependency_diagnostics` and
  `northstarcpp_editor_asset_thumbnails`: PASS (CTest 3/3).
- Complete editor asset-pipeline smoke remains blocked by the already absent
  `characters/abby/materials/abby.ymat`, belonging to pre-existing character
  import work. The initial Registry/NSP `characters/tmp` mismatch was fixed.
- Previous `refine_shared_asset_categories.py --verify` is separately blocked
  by an already missing Abby animation graph, unrelated to this migration.

Manifest: `docs/SHARED_ASSETS_MIGRATION_2026-11-23.json`.
Layout guide: `engine/northstarcpp/resources/sharedAssets/README.md`.

No commit/push. No unrelated edits overwritten.
