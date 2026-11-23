# NorthStarCpp — streaming(3).zip architecture audit

Date: 2026-11-20. Status: implemented and tested CPU streaming improvements;
end-to-end GPU parity is not claimed.

## Source reference
The attached archive streaming(3).zip has 41 entries: one directory,
17 C++ translation units, 17 headers, five PSC files and one makefile.
Expanded size: 1,167,091 bytes. The reference depends on external engine
modules not present in this archive, so it cannot prove full runtime parity.

Reference responsibilities:
- streaming.h/.cpp: module-level resource requests, residency and lifecycle
- streamingrequestlist.*: repeated request sets, recording/playback, profiling
- streamingcleanup.*: reclaiming memory, pinning and out-of-memory decisions
- PrioritizedClipSetStreamer.*: animation dictionary priority, groups/budgets
- ScriptPreload.*: script resource preload handles and release
- BoxStreamer / zonedassetmanager: spatial scheduling
- streamingdebug*, ResourceVisualizer: telemetry and memory visualizations
- populationstreaming.*: scene population/vehicles/ped demand

Conceptual audit only: no third-party source code was copied.

## NorthStar existing architecture
- AssetStore / AssetStreaming: async queued CPU read/decode, three priority
  tiers, deduplication, queue aging, critical reserve, shared mount generation
  invalidation, LRU CPU decoded cache, named VFS and archive providers.
- SceneCellAsyncResidency: chunked NEF8 v2 sector loading, independent workers
  (max 16 in-flight), bounded compressed+expanded working set (32 MiB target),
  cancel-on-unload and nonblocking frame polling.
- StreamBudgeter: adaptive per-frame budget for scene/HLod prefetch.
- AssetZones: point/velocity lookahead, distance-based prioritization,
  zone hysteresis, old 256-active limit.
- D3D12 UploadPages / Vulkan texture staging: present but not attached
  to one end-to-end GPU residency owner.

## Improvements implemented

1. AssetStreaming now supports 1..8 worker threads (AssetStore uses 3).
   The direct cache unit fixture continues to use one worker to prove
   deterministic priority ordering, FIFO, aging and cancellation.
2. AssetRequest<T>::try_get provides zero-wait frame-loop polling.
   It returns empty for unready or invalidated handles, while a completed
   failure still propagates as an exception. Explicit get() remains
   blocking for test/offline tasks.
3. StreamingStats now exposes request lifetime metrics: queued, loading,
   resident, CPU decoded bytes, submitted, deduplicated, cache hits,
   promotions, completions, failures, rejected, abandoned, evicted,
   max simultaneous loads and oldest pending milliseconds.
4. AssetZones now admits no more than 8 cold requests per update, or 2
   when queue pressure exceeds 48 or memory occupancy reaches 256 MiB.
   Priority promotions are immediate and do not duplicate pending work.
   Deferred work is retried on later updates.
5. Regression tests:
   - asset_streaming_internal_smoke: concurrent 3-worker decode, cache,
     LRU, pinning, shutdown, remount epoch, priority and queue aging.
   - asset_streaming_vfs_async_smoke: real Directory VFS reads, lookahead,
     20-asset zone admission (8,8,4 over three updates), remount and
     failure-free request telemetry.
   - scene_chunked_stress: 768 NSCN/NEF8 v2 sectors, 24 sparse reads.

## Validation
The MinGW/GCC Release out/build Player was successfully relinked after
the streaming worker changes. Six focused tests passed:
- northstarcpp_asset_streaming_internal
- northstarcpp_asset_streaming_vfs_async
- northstarcpp_scene_chunk
- northstarcpp_scene_chunked
- northstarcpp_scene_chunked_stress
- northstarcpp_player_sdk_boot_compatibility

The Player compatibility test started NorthStarFirstPersonPlatform,
AbbyPistolDemo and KaylaNightCity through no-window runtime bootstrap.
NorthStarWeaponRange/main.nscn was absent in the current workspace and
was explicitly skipped, never silently counted as PASS.

## Remaining differences from the reference

NOT YET PROVEN:
- Provider contexts serialize file reads via AssetStore state mutex:
  three decode threads are not three independent parallel disk reads.
- Unified CPU/GPU memory and VRAM budgets, GPU-fence-based residency,
  mip and mesh-LOD progression, truly asynchronous GPU upload.
- Request-list recording/replay and long-lived common dependency sets.
- Animation clip dictionary priority groups and scripted preload handles.
- Memory-fragmentation/out-of-memory strategies beyond CPU LRU.
- p95/p99 I/O, decode and GPU upload timings integrated into debug UI.
- Scene-level visual GPU test of Night City under sustained travel,
  rapid turn, teleport and unload/reload.
- Provider mount transitions can still wait for in-flight loaders,
  whose shared mount lock protects the provider context.

Production next steps: independent provider read snapshots,
GPU residency+fences, mip/LOD streaming, scene activation budgets,
centralized VRAM/CPU budget coordination, debug overlays and full
D3D12/Vulkan Night City performance capture.

No production dist replacement, commit or push were performed.
