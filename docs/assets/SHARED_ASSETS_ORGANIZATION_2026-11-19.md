# NorthStarCpp shared asset layout and source/runtime ownership

Date: 2026-11-19.

## Authoritative runtime root

`engine/northstarcpp/resources/sharedAssets/` is the VFS-visible library of reusable assets. The asset catalog and NSP packer expect stable logical paths relative to this root. Reorganizing a path requires updating authored XML, JS, C++, tests, NSP references and any binary NEF8 metadata that embeds that exact path. Never apply an unverified bulk rename or silently create duplicate runtime aliases.

| Namespace | Ownership | Semantic hierarchy |
|---|---|---|
| `api/` | Engine JavaScript API and .d.ts | Service/module group |
| `characters/` | Reusable character bundles | `<character>/models,materials,textures,animations` |
| `animations/` | Generic animation dictionaries and weapon clips | `common/`, `weapon/<weapon>/` |
| `audio/` | Runtime NAC sound banks | `footsteps/`, `weapon/<weapon>/` |
| `materials/` | Shared XML/NEF8 material dictionaries | Weapon/environment/vehicle families; avoid duplicates in models |
| `models/` | Shared meshes and skeletons | `weapon/<weapon>/`, `vehicles/` |
| `prefabs/` | Reusable prefab metadata | `characters/`, `weapon/`, `traffic/` |
| `textures/` | Runtime YTD/DDS and effect textures | `environment/{cloudhats,water,weather}/`, `sky/`, `vfx/weather/`, `weapon/` |
| `collisions/` | Reusable YBN collision dictionaries | `props/` |
| `cinematics/` | Camera and timeline assets | `intro/` |
| `particles/` | Particle definitions | `weapon/` and engine-wide effects |
| `shaders/` | Runtime-authored shader assets | `sky/`, generic shaders in root |
| `ui/` | Game UI layout assets | Public logical paths preserved until validated migration |
| `icons/` | Editor/content browser icons | `assetBrowser/`, `playIcons/` |
| `vehicles/` | Native .nvehicle asset definitions | Vehicle family |

Abby's reusable locomotion animation graph is now alongside her own YCDs at `characters/abby/animations/abby_locomotion.nagraph.xml`. `cinematics/intro/northstar_intro.camera-cutscene.json` and `collisions/props/prop_barier_conc_01a.ybn` have semantic homes. The identical extra `models/weapon/weapon_shell.ymat` was archived; the one canonical material remains at `materials/weapon_shell.ymat`. An existing real Ellie preview model is referenced by `prefabs/characters/ellie_preview.nprefab`.

## Editable, private source assets (not VFS)

The workspace contract's separate authored source root is:

```text
C:/Users/Kayla/Documents/NorthStar/Shared/Source/NorthStarCpp/
  characters/ellie/          original PAK, ICE, VRAM and import reports
  characters/isaac/          original VRAM and import reports
  environment/sky/           extracted source DDS, PNG previews and report
```

These are private import/authoring inputs, not runtime VFS mounts. Their source bytes must not be committed to the public repository or included in redistributable NSP/dist packages. Imported runtime YDD/YMT/YTD/YMAT assets remain in the sharedAssets namespace and their logical paths are unchanged. The `models/vehicle_lab` and `textures/vehicle_lab` local source-lab assets are deliberately left in place for local editor usage and still explicitly excluded from redistributable NSP by `tools/pack_nsp.py`. Do not move them without a separate live editor dependency audit.

Scriptable source locations are centralized in `tools/shared_asset_locations.py`. The original imported sidecar JSON paths have been rebased (5 reports) without changing binary texture, model or animation source payloads.

## Backups and recovery

27 `.bak-*` files were moved, without deletion, to:

```text
NorthStarCpp/.northstarcpp/backups/sharedAssets-layout-20261119/
```

The archive also contains original versions of the text files updated by the migration, the byte-identical duplicate material, and `migration_report.json`. Do not wipe this backup directory until independent full-build QA and review. The original `sharedAssets` tree no longer contains `.bak-*` siblings or raw private PAK/ICE/VRAM source streams.

## Reproducible QA

```powershell
python tools/dev/organize_shared_assets.py --verify
python tools/dev/refine_shared_asset_categories.py --verify
python tests/ellie_nsp_source_exclusion_smoke.py
python tests/ellie_native_extraction_smoke.py
python tests/ellie_native_material_skin_smoke.py
python tests/isaac_native_assets_smoke.py
python tests/sky_assets_smoke.py
```

The two migration tools accept a read-only dry-run before their one-time `--apply`; after migration use `--verify` (running `--apply` again is intentionally refused).

Packaging inventory uses `tools/pack_nsp.py:inventory`, which must contain the three new logical asset paths and never contain source research files or old duplicates.

## Actual local packaging result

A fresh, **non-production** NSP was built at `out/sharedAssets_layout_qa_20261119.nsp` and independently verified: **303 assets, 358,903,756 bytes, valid NSP v1 index and payload CRCs**. The canonical material, moved Abby animation graph, concrete barrier, new intro cinematic and Ellie preview prefab are included. This test file remains under ignored `out/`; it must not be distributed with proprietary game-derived assets.

Python file-level QA passed for the source NSP exclusion test, Ellie native extraction, Ellie material/skin integrity, Isaac native assets, and sky/cloud extraction (sky test passed after the source move; a later repeat attempt encountered intermittent tool connection errors).

## Remaining verification

The file-level source checks and NSP inventory are not substitutes for production Qt Editor/Player asset previews, actual game scene loading, a fresh full CMake/Qt rebuild or D3D12/Vulkan rendering. Do not claim GPU/runtime acceptance until these are independently executed.

No commit, push, or production executable replacement is performed by this migration.
