# NorthStarCpp Scene / reference streaming architecture review
Date: 2026-11-20
Reference: user-provided `scene(2).zip` (210 entries, about 3.94 MB uncompressed). The archive contains C++ subsystem sources, **not** a playable scene or a map asset. No proprietary source code was copied into NorthStarCpp.

## Reference comparison

| Reference area | Relevant concepts observed | NorthStarCpp status |
|---|---|---|
| `scene/streamer/SceneStreamerMgr`, `SceneStreamerList`, `SceneStreamerBase` | Separate streaming selection, load requests, visibility/priority buckets and streamer diagnostics | `SceneWorld::update_cell_selection`, `SceneCellAsyncResidency`, `SceneChunkReader`, `stream_budgeter.hpp`; selection and per-update limits exist. No claim of original streaming-priority parity |
| `scene/EntityBatch*` and `scene/EntityIterator` | Batched instances and entity iteration without exploding per-object state | `SceneWorld` static HLOD clusters and ECS object handles; actual GPU-instancing parity not verified |
| `scene/lod/LodMgr*`, `LodScale*` | Distance and hierarchical LOD / transitions | `SceneWorld` two HLOD tiers, per-object LOD near/far; full alpha fading and LOD policy not equivalent |
| `scene/portals/*` | Room/portal reachability, aperture/frustum culling | `SceneWorld` optional camera frustum and portal clipping, with fail-open overflow; complex interior semantics need tests |
| `scene/loader/*`, `scene/DataFileMgr` | Data-driven map dependencies and persistent streaming catalogs | Native versioned NEF8 scenes, opaque plugin records, indexed compressed cell ranges; not the same file/metadata ABI |
| `scene/debug/SceneCostTracker*` | Visibility/streaming cost analysis and profiling | `SceneCostProfiler`, `SceneStreamingDiagnostics`, cell telemetry; GPU measurements not included in offline CPU tests |

## Local implementation changes

**Chunked Scene NEF8 storage** — `modules/host/scene_nef8_chunked.cpp`:
- Incremental BLAKE3 for global scene content in the writer and decoder, avoiding a second contiguous expanded-scene allocation.
- Full-file decoding now uses `std::string_view` compressed-cell slices borrowed from the original file buffer instead of separately allocating and copying the compressed payload of every cell; range and integrity checks remain mandatory.
- Record ordinal → cell-index tracking in the first verified decode; semantic ownership checks use this map instead of inflating, parsing, and CRC/BLAKE3-verifying all chunks again.
- Retains compressed-cell checksums, per-record CRC, deterministic ordinals, opaque component bytes, independent range reads, and wire format v2.
- Pre-reserved cell, entity, decoded-record, index and payload containers where possible. Scoped `std::string_view` lookup keys borrow names from immutable input Scene.
- **Existing persisted NEF8 schema remains unchanged.**

**Scene save** — `modules/host/scene.cpp`:
- Canonical v3 scenes now serialize by const reference; they no longer incur a full `Scene` object/component/opaque-blob copy before save.
- Legacy v1/v2 migration still uses an explicit copy and preserves the old conversion behavior.
- The existing idempotent, atomically replaced scene file write remains in use.

**World frame update** — `scene_world.cpp` and `scene_world.hpp`:
- Layer visibility lookup built once, then updated by `set_layer_visible`. Removes a new `unordered_map` rebuild in every frame.
- Reserves stable capacities for visibility/resident/hierarchy arrays, cell transitions and selection queues.
- HLOD keeps reusable member-vector storage across visibility selections. Initial reserve is bounded to 64 proxies, growing to active high water rather than reserving every authored cluster in a huge world.
- Public method names, scene file format and JavaScript `engine.*` behavior unchanged. **SceneWorld private C++ object size changes**: rebuild every C++ binary consumer together; do not mix old binary plugins with the changed class layout.

## Verified

- Native CMake/Ninja compilation of changed Scene chunk and SceneWorld translation units: PASS.
- `northstarcpp_scene_world_v3`, `northstarcpp_scene_chunk`, `northstarcpp_scene_binary`, `northstarcpp_scene_chunked`, `northstarcpp_scene_chunked_stress`: **5/5 PASS** after storage and Scene save changes.
- Existing chunked regression exercises corrupted chunk CRC, tampered index, opaque plugin data, independent disk cell reads and deterministic binary roundtrips.
- Measured via the repository's offline `northstarcpp_scene_project_profile.exe` (1000 frames each):
  - Authored KaylaNightCity main scene: 180 objects, 0 cells, 7 HLOD clusters; CPU p50/p95/p99 = 2/2/2 µs.
  - **Synthetic 8x8 tiling**, not the authored world: 11,520 objects, 64 cells, 456 HLOD clusters; CPU p50/p95/p99 = 43/47/49 µs.
  - CSV output under `out/qa/scene_reference_20261120/`. Measurements are SceneWorld-only CPU timings on this host; no renderer/physics/GPU/VRAM costs, no pre-change A/B baseline.

## Limits and follow-up

- The current NEF8 v2 full-file guard remains 16 MiB, with 65,536 records and up to 8,193 chunks. Making worlds much larger requires **multi-file sector manifests and streaming across scene shards** or a versioned new schema; do not simply disable security bounds.
- Scene streaming selection currently traverses all authored cells when camera/pin selection changes; a separate spatial cell-candidate index is a possible next improvement for thousands of simultaneously mounted cells.
- Portal clipping and portal adjacency use temporary per-update containers; a bounded scratch arena can be added once multi-room/portal measurements justify it.
- GPU HLOD geometry instancing, texture residency, physics streaming and render-thread frame-time must be measured separately.
- No production `dist` replaced, no commit or push. Development binaries under `out/build` were rebuilt by the tests.
