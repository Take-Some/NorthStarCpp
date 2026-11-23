# NorthStar Skeleton Registry

The engine-wide VFS catalog is `characters/skeleton_registry.json`.
Skeletons are addressed by **NorthStar archetype IDs**, not by the name of
their source game or an extraction tool.

## Active native skeletons

| Stable ID | VFS path | Joints |
| --- | --- | ---: |
| `humanoid.male.base` | `characters/humanoid/skeletons/male_base.ymt` | 71 |
| `humanoid.female.base` | `characters/humanoid/skeletons/female_base.ymt` | 71 |
| `humanoid.male.large` | `characters/humanoid/skeletons/male_large.ymt` | 71 |

The original hierarchy, joint ordering and bind pose are preserved. Only
the native YMT envelope's `logical_path` metadata is rebased to the
NorthStar namespace. Import source and checksums are retained in registry
metadata for provenance and reproducibility, **not** in public IDs or
runtime asset paths.

## Planned character-specific rigs

`character.abby` is reserved for Abby's separate detailed skeleton.
It is not interchangeable with the base humanoid skeletons. When source
assets are absent, the registry records `available: false` and rejects
instantiation, instead of creating an approximation or placeholder.

## C++ usage

```cpp
#include <northstarcpp/assets.hpp>
#include <northstarcpp/skeleton_registry.hpp>

auto registry = northstarcpp::SkeletonRegistry::from_assets(assets);
auto const* preset = registry.find("humanoid.female.base");
if (preset && preset->available) {
    auto skeleton = registry.instantiate(assets, preset->id);
}
```

The `AssetStore` must have the shared assets VFS mounted. A template does
not guarantee compatibility with any arbitrary mesh or animation: source
bone palettes, inverse bind matrices, weights, and animation retargeting
are verified separately.

## Updating the library

```text
python tools/qa/install_native_humanoid_skeletons.py --apply
python -m unittest tests.test_engine_skeleton_registry tests.test_native_humanoid_skeletons -v
```

Existing benchmark imports and their source-correlation evidence are retained
for compatibility and auditing. They are not public engine presets.
