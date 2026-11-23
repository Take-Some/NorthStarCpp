# NorthStar engine sharedAssets

This directory is the **engine-owned, VFS-visible runtime asset root**. Each path
below is a public logical asset reference once published through the NSP packer.
All projects may mount these shared resources, but must not mutate them during
project asset cooking.

## Canonical categories

| Category | Layout / purpose |
|---|---|
| `api/` | JavaScript/TypeScript engine services, one module namespace per folder |
| `animations/` | Engine-wide clips; weapon clips live in `weapon/<family>/` |
| `audio/` | NAC sound banks under `footsteps/`, `weapon/<family>/` |
| `characters/` | Runtime character bundles and humanoid variants; garments and accessories grouped by identity |
| `cinematics/` | Native cutscene authoring resources, grouped by sequence |
| `clouds/` | Public SkyEnvironment cloud preset namespace (kept at root for the sky API) |
| `collisions/` | Reusable YBN colliders by actor class |
| `icons/` | Editor icons: `assetBrowser/`, `playIcons/`, `terrain/` |
| `materials/` | YMAT dictionaries, including `weapon/`, `vehicles/`, `foliage/` |
| `models/` | YDD/YDR/YMT geometry, weapons, vehicles, foliage |
| `particles/` | Generic YPT/NPTFX effects and `weapon/` effects |
| `prefabs/` | First-class NPREFAB bundles under `characters/`, `weapon/`, `traffic/` |
| `shaders/` | Sky, VFX, weather, diagnostic and legacy shaders grouped by purpose |
| `textures/` | YTD/DDS/textures under `sky/`, `environment/`, `foliage/`, `vfx/`, `weapon/` |
| `timecycles/` | Public Timecycle preset namespace (kept at root for the sky API) |
| `ui/` | NUI documents. Existing runtime paths remain stable |
| `vehicles/` | Native NVEHICLE definitions |

## Structural conventions

- A new material/texture/model belongs in the corresponding type namespace,
  grouped by logical object or feature. Avoid putting YMAT files in `models/`.
- Actor-specific character content stays in its character bundle; shared humanoid
  rigs live under `characters/humanoid/`.
- Internal tools must use VFS-relative paths, not an absolute Windows path.
- Do not rename publicly referenced assets merely to shorten a path. The sky
  and UI demo paths, for instance, may appear in C++, scripts, tests and binary
  NEF8 metadata.
- Existing `skydome` root paths remain unchanged because many systems and
  binary assets still refer to them.
- Legacy weapon YMAT VFS names embedded in native YDD metadata resolve through
  the central `AssetStore` fallback, but a mounted project override retains
  precedence over these redirects.
- Raw source/research material should live outside this root. The current
  `characters/tmp/` workbench is intentionally **excluded from NSP packages**
  until reviewed/promoted to stable runtime character assets.
- Local traffic-model research assets (`models/vehicle_lab/`,
  `textures/vehicle_lab/`, `materials/original_traffic.*`) retain their
  original locations and the packer's redistributable-source exclusions.
- Source files inside `characters/**/source/` are excluded from NSP packages.

## Checked migration

The guarded layout tool updates the eight low-risk canonical files listed in
`docs/SHARED_ASSETS_MIGRATION_2026-11-23.json`. It preserves SHA-256 hashes,
declines a dirty source, refuses unresolved binary references and updates
explicit allowlisted C++ tests and migration code only.

```powershell
python tools/dev/shared_assets_layout.py --verify
python tests/ellie_nsp_source_exclusion_smoke.py
```

Any later move must update the authoring/cooking pipeline, XML/JSON/script
references, binary metadata where necessary and regression fixtures together.
No duplicate aliases or symbolic links are used.
