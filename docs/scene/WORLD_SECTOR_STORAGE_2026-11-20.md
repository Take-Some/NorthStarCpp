# NorthStarCpp WorldPartition — multi-file scene storage v1

Date: 2026-11-20. Implemented locally in the GNU GCC/MinGW NorthStarCpp tree. No commit or production executable installation.

## Format and lifecycle

```text
<world root>/
  world.nworld                     # NSWM v1 metadata/index (NOT a monolithic NEF8)
  sectors/g<immutable-generation>/
    global.nscn                    # persistent Scene v3, NEF8 v2
    sector-1.nscn                  # ordinary NEF8 v2, one authored cell
    sector-2.nscn
    ...
```

The `.nworld` index has a 32-byte fixed header (`NSWM` magic, version 1, sector count, payload byte length and CRC32) and per-sector entries with stable cell name, normalized relative NEF8 filename, AABB, always-loaded flag, validated chunk offset and compressed/expanded/record counts. Each entry is a 52-byte fixed record followed by the name and path. The first entry names the persistent root (`cell=""`). Payload and file lengths are bounded.

The index is published **after** all NEF8 shards are written and verified; a new save uses a new generation of shard filenames so readers holding an older index keep seeing its older files. No automated garbage collection of unused generations is performed.

Invalid CRC, malformed/duplicate paths or cell names, directory traversal, nonfinite boxes, unexpected shard chunk layout, changed NEF8 byte counts or corrupted native chunk checksums are rejected. The persistent root NEF8 contains global records, persistent entities and world settings only; the authoritative cell bounds/names are stored in the manifest and reconstructed when the root is loaded. Older roots containing an identical cell directory remain readable.

The existing `NEF8 scene chunked v2` wire format, individual sector record CRC and BLAKE3 remain unchanged. A **single sector file** is still limited to 16 MiB.

## Public APIs and runtime use

```cpp
#include <northstarcpp/scene_sectors.hpp>
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/scene_world.hpp>

auto manifest = northstarcpp::save_partitioned_scene(
    authored_scene, "World/world.nworld");

// Loads only persistent entities and cell topology, NOT the whole world.
auto root = northstarcpp::load_scene("World/world.nworld");
northstarcpp::SceneWorld world(std::move(root));

// This same loader supports either a .nscn or a .nworld path:
northstarcpp::SceneCellAsyncResidency chunks("World/world.nworld", 4);
world.update({200.f, 2.f, 0.f});
chunks.apply(world); // nonblocking, bounded I/O
auto const* records = chunks.records("district_a"); // available when resident
```

For VFS archives the alternate `SceneCellAsyncResidency(AssetStore const&, virtual_path, max_in_flight)` path resolves `.nworld` sector paths relative to the index. `AssetStore::request_scene` and `load_scene` can load a `.nworld` **persistent root**; the Editor streaming source recognizes its NSWM magic. `save_scene(scene,"world.nworld")` intentionally throws to avoid overwriting the sector manifest with a partial root Scene. Save a whole partitioned authoring document using `save_partitioned_scene` instead.

`SceneSectorSpatialIndex` constructs a balanced median-split BVH over sector AABBs in `O(N log N)` expected time, then supports sparse sphere queries. A separate constructor accepts `std::vector<SceneCell>`; `SceneWorld` now uses it for selection instead of enumerating every authored cell on camera movement. Candidate scratch capacity, generation stamps, dense active-cell slots and a fixed BVH traversal stack avoid frame-by-frame temporary hash containers and complete cell scans. Active-cell hysteresis, pinning and per-frame budgets are preserved.

## Tests performed

| Test | Result |
|---|---|
| 48-sector full functional fixture | PASS — disk/VFS, async residency, CRC, path rejection, stale index detection, stable entity IDs, compact persistent root |
| Aggregate >16 MiB | PASS — 100 independent sector files totaling **19,724,285 bytes** |
| BVH selection equivalence | PASS — 1024 cells, 220 camera/pinning updates against full reference scan |
| Existing SceneWorld smoke | PASS — isolated GCC build with new code |
| GCC syntax/compilation | PASS — modified `scene.cpp`, `scene_nef8_chunked.cpp`, `scene_sectors.cpp`, `assets.cpp`, `scene_world.cpp`, new tests, Qt `window_scene_streaming.cpp` syntax |

Tests were compiled and linked into **`out/qa/world_sector_build`**, using GNU GCC and the development static libraries with changed objects explicitly linked first. The canonical `out/build` Ninja regeneration was blocked by `ninja: error: failed recompaction: Permission denied`; no shared build cache was deleted or reset. The three new CTest targets are registered in CMake but a clean full CI/build root has **not** been verified. No GPU or Qt visual acceptance and no A/B frame-time comparison were performed.

Source test targets:
- `northstarcpp_scene_sectors`
- `northstarcpp_scene_sectors_stress`
- `northstarcpp_scene_sector_selection`

## Remaining blockers before full large-world production support

1. **Runtime entity materialization**: `SceneCellAsyncResidency` currently exposes validated native records. Editor/Player do not yet instantiate and evict all sector-owned ECS/physics/renderer entities from those records automatically. The persistent root intentionally contains no sector-owned entities.
2. **Authoring**: editor can open the persistent root/index and drive asynchronous loading; transactional per-sector editing and saving from the Qt UI need a new world-aware authoring service. Generic save is deliberately blocked for `.nworld`.
3. **Metadata cap**: current `Scene V3` validation retains an 8,192-cell in-memory limit and an authored monolithic-scene object limit. Manifest can index more descriptors, but `SceneWorld` still requires bounded root metadata. For much larger worlds, add paged topology and shard-local ECS worlds.
4. **Spatial and GPU performance**: BVH makes cell selection sparse, but `SceneWorld` still visits its *resident/known authored objects* during visibility and source-scene animation. GPU instancing, residency budgets, physics transfer, seamless vehicle/passenger movement and GPU timestamps require separate end-to-end checks.
5. **Generation cleanup and disk transaction**: old generations are preserved to protect readers. Pruning must be explicit, reference-counted or epoch-based; never automatically erase files referenced by an active manifest.

No part of the supplied external reference archive was copied into the implementation.
