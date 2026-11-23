# GPU Asset Residency P0 — NorthStarCpp

Date: 2026-11-20
Build root: out/build (MinGW GCC)
Status: P0 CPU-to-GPU lifecycle implemented and tested in runtime; real
D3D12/Vulkan material upload stalls reduced. All resource categories are
not yet routed through one production GPU manager.

## Why
The older AssetStreaming owned asynchronous CPU decoding only, while the
renderers owned uploads, texture caches and GPU memory independently.
This allowed material texture uploads to stall at GPU queue/device waits
and left no shared budget or fence-safe eviction contract for objects
coming from AssetStore.

## Implemented
1. gpu_asset_residency.hpp and gpu_asset_residency.cpp:
   - Provider-neutral owner for async AssetStore requests.
   - Resource kinds: texture (NEF8/YTD decoded texture), mesh (YDD
     DrawableResources with dependent materials/textures), animation
     (encoded file bytes, not yet validated/decompressed animation curves).
   - Phase enum: queued, loading, decoded, uploading, resident, evicting,
     evicted, failed.
   - All CPU work delegated to AssetStore's asynchronous worker pool.
     tick() only polls already-ready futures. It does not wait for disk.
   - Backend Adapter contracts: estimate GPU bytes, submit GPU copy into
     backend-owned staging, return actual handle/allocated bytes/transfer
     fence, completed-transfer/render fences, and destroy native allocation.
   - GPU handle becomes visible only after transfer fence completes.
   - mark_used() records real last-render fence. Evicting resources cannot
     be destroyed until BOTH transfer and render fences pass.
   - Deduplicated owner counts and priority promotions; cancellation on
     release, stale VFS generation and explicit shutdown.
   - Budget defaults: GPU allocation 512 MiB, decoded working set 64 MiB,
     max upload bandwidth 8 MiB/frame and 4 upload submissions/frame.
     A single oversized frame job may exceed per-frame transfer budget
     if it fits total VRAM; it must not starve indefinitely.
   - Status and stats expose resident/inflight/retiring bytes and counters.

2. Existing AssetRequest<T> gained generation_token() so manager retains a
   tiny mount-epoch invalidation signal without pinning decoded CPU memory
   after submitting a GPU-owned staging copy.

3. Real D3D12 material texture submission:
   - RendererState::set_material_batches uses UploadPages to keep staging
     alive until queue fence. Removed redundant wait_for_fence(ticket)
     directly after queue->Signal(). Material draw consumes textures on the
     SAME direct queue, preserving GPU ordering. Other safety waits for
     single-buffered descriptors/geometry remain.

4. Real Vulkan material texture submission:
   - upload_material_texture now submits VkCommandBuffer with VkFence and
     does NOT call vkQueueWaitIdle for every texture.
   - staging VkBuffer/VkDeviceMemory and command buffers are retained
     until fence completion; collect_material_transfers() polls GPU status
     without blocking and releases only completed transfers.
   - Material rebuild no longer calls full vkDeviceWaitIdle because
     Renderer::draw already awaited the preceding graphics frame fence.
   - An aborted frame may submit copies without the next frame fence.
     Material destination images are retained separately until the actual
     transfer fence signals, avoiding use-after-free.
   - Shutdown still waits for actual device idle before destroying all
     native resources.

## Validation
- Runtime gpu_asset_residency_smoke: real VFS CPU requests, two independent
  fake queue fences, duplicate references, VRAM pressure, deferred reload,
  stale mount, async error propagation, cancellation, shutdown failure
  while GPU in flight.
- gpu_asset_native_inputs_smoke: genuine NEF8 YTD textures and YDD
  geometry decoded by AssetStore asynchronously; verifies typed payload
  handoff and fence-owned lifetime with a deterministic test GPU backend.
- scene_gpu_residency_smoke: prior per-sector ownership/fence regressions.
- asset_streaming_internal and asset_streaming_vfs_async: pre-existing
  multiworker, lookahead, cancellation, retry and priority regressions.
- sky_gpu_uniform_d3d12_hardware and sky_gpu_uniform_vulkan_hardware:
  real GPU renderer tests after the changed texture upload paths.
- player_sdk_boot_compatibility: no-window runtime startup of available
  game projects.
- Both rendering DLLs and Player linked with MinGW GCC out/build.

## Important boundaries
The P0 manager's Adapter is a typed provider contract, not yet a shared
renderer-exported C ABI. The new manager is linked into runtime and
its CPU dispatch tested with native YTD/YDD assets, but the actual game
Viewport has NOT yet been switched over to the new manager for all
materials, meshes, animations and physics GPU data.
The D3D12/Vulkan material uploads above are production renderer code,
but their texture caches still have individual residency policy.

The GPU Native Input test's adapter simulates submission and fences; it
does not constitute hardware validation of the manager's Adapter ABI.
The D3D12/Vulkan Sky tests run real GPU work but do not prove gradual
per-mip or per-LOD streaming, upload p95/p99, memory fragmentation
or zero render-thread stalls in a full Night City traversal.

Remaining work before marking full production P0 complete:
1. Introduce optional renderer provider GPU Asset Residency ABI exposing
   actual D3D12/Vulkan typed upload tickets, fence completions and safe
   destruction, then wire the Viewport resource importer to Adapter.
2. Permit mesh subresource and texture mip streaming, not just the current
   whole decoded asset, with per-LOD and per-mip priorities.
3. Coordinate GPU budget with material cache / world texture pool /
   rigid geometry and the memory allocator on both providers.
4. Separate native Vulkan transfer queue when available, resolve queue
   ownership for textures and buffer memory barriers.
5. Run real GPU stress with Night City camera teleport, reverse traversal
   and many active textures: VRAM, CPU/GPU p95/p99, 1% low, upload queue
   wait time, device-lost recovery, fail-injection on staging and fences.
6. Add explicit error recovery policy for asset source invalidation and
   material fallback while GPU uploads are pending.

No original third-party source copied, no production dist replacement,
commit or push performed.
