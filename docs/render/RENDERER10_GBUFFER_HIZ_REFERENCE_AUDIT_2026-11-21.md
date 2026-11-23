# NorthStarCpp — renderer(10).zip reference and GPU acceptance

**Date:** 2026-11-21. **Source:** user-provided `renderer(10).zip`
(289 archive members; `renderer/` tree). Architectural reference only:
no original game source transplanted into NorthStar's codebase.

## 1. What the reference actually contains

| Reference module, line | Observed responsibility | NorthStarCpp implementation |
| --- | --- | --- |
| `renderer/Deferred/DeferredConfig.h:23-29` | Four GBuffer color render targets plus separate depth; packed legacy lighting parameters | Versioned v1/v2 GBuffer: 3 or 4 MRT, separate typed depth. **Not binary-compatible packing** |
| `renderer/Deferred/GBuffer.cpp:206,594,655` | Allocate targets; bind/unbind render targets and depth | Vulkan dynamic rendering, D3D12 resource-state manager and Render Graph |
| `renderer/Deferred/GBuffer.cpp:716` | Console-specific HiZ restoration | Modern R32F compute depth pyramid for Vulkan and D3D12; do not equate the two operations |
| `renderer/Deferred/GBuffer.cpp:1155,1169` | Depth priming / dynamic-decal GBuffer target copy (platform conditional) | Dedicated depth prepass / dynamic decals **not yet complete** |
| `renderer/RenderPhases/RenderPhaseDefLight.cpp:803,893,900,1093,1461` | Ordered GBuffer, depth downsample and SSAO render phases | Dependency-driven Render Graph; GPU HiZ before/after relevant passes |
| `renderer/Lights/TiledLighting.cpp:138,525,762` | Minimum-depth reduction, tile light rendering and adaptive depth | NorthStar 32x32 tiled light cache; GPU tile-light classification/min-max depth culling **future work** |
| `renderer/occlusion.cpp:566,750,1177,1298` | Software rasterized occluders, water/HiZ masks, async occlusion jobs | GPU previous-frame HiZ + compute visibility + indirect commands. Static opaque materials verified; other categories outstanding |
| `renderer/Deferred/DeferredLighting.cpp:1271-1274,1314` | Read MRT0–MRT3 and SSAO during deferred lighting | Versioned PBR lighting, Material AO, SSAO, CSM, GGX/PCSS |
| `renderer/SSAO.cpp`, `PostProcessFX.cpp` | Multiple AO techniques and postprocess chains (including DOF, blur, motion effects) | Existing NorthStar SSAO/HDR/Bloom/FXAA and temporal infrastructure; **not feature parity** |
| `renderer/Entities/InstancedEntityRenderer.cpp` | GPU-related batching/instancing architecture | NorthStar native rigid GPU instance buffers; per-instance HiZ and compact indirect work lists **not yet complete** |

### GBuffer formats must not be copied literally

The reference's legacy GBuffer semantics:

- RT0: albedo RGB, **SSA** alpha.
- RT1: normal RGB, auxiliary twiddle alpha.
- RT2: diffuse/specular mix, specular exponent, Fresnel, shadow.
- RT3: natural/artificial ambient, emissive, skin/reflection intensity.

NorthStar currently owns a different PBR contract:

- MRT0: albedo RGB + coverage alpha.
- MRT1: world normal RGB + signed roughness alpha.
- MRT2: emissive RGB + metallic alpha.
- MRT3 (v2): material AO, clearcoat, sheen, reserved.
- Depth: separate sampleable D32/R32 target.

Changing NorthStar's packing to the legacy format would silently corrupt XML YMAT,
Material Graph, SSAO and lighting. Feature parity means **equivalent functionality**,
not binary/semantic aliasing.

## 2. Implemented in NorthStarCpp (Vulkan and D3D12)

- Shared versioned GBuffer layout and debug views; Vulkan v2 material fragment
  now writes AO/Clearcoat/Sheen for both standard materials and Material Graph.
- Shared material variant validator now accepts strictly whitelisted expression
  directives for AO, Clearcoat, Sheen in addition to its original five outputs.
- HiZ max-depth pyramid generated on GPU with mip reduction, explicit
  resource-state transitions and correct depth history.
- Conservative GPU occlusion culling: Vulkan `vkCmdDrawIndirect`; D3D12
  `ExecuteIndirect`. A zero instance count suppresses covered opaque draws.
- Camera/geometry temporal history invalidation; on camera motion the newly
  exposed geometry is rendered without stale occlusion.
- Vulkan CSM-disabled descriptor pool validation error corrected.
- Material Graph smoke fixture decoupled from an individual game project.

### Acceptance evidence (NVIDIA Quadro RTX 4000)

1. Vulkan HiZ A/B: 1/2 candidate draws suppressed on GPU; 0 differing image pixels.
2. D3D12 HiZ A/B: 1/2 candidate draws suppressed on GPU; 0 differing image pixels.
3. Camera change on **both** APIs: 4,293 previously obscured green pixels
   are visible again; 0 pixels differ from direct rendering.
4. Vulkan MRT3: AO/clearcoat/sheen changes measured on 63,252 pixels each.
5. D3D12 MRT3: AO 63,260; clearcoat 63,260; sheen 63,252 changed pixels.
6. Eight GPU Device Probe feature combinations passed: legacy/v2 GBuffer,
   RGBA16F/SNORM8 normals, HiZ, deferred, HDR, SSAO and shadows.
7. Targeted CTest regression: **14 / 14 passed**, including both MRT3 GPU
   acceptance tests, both HiZ GPU tests, Vulkan Validation, graph and shadows.
8. Dynamic-capacity regression: **4 / 4 CTests passed** (normal + growth for
   Vulkan/D3D12). A 72-batch scene triggers capacity 64 -> 128; both GPUs
   suppress 71 fully hidden batches, then suppress 0 after moving the camera.
   Pixel-accurate A/B output remains unchanged in both phases.

These tests confirm **correctness of specific controlled scenes**, not production
frame-rate gains, mass-scene culling efficiency, or universal renderer parity.

## 3. Work remaining to reach full reference-level coverage

**P0 — high-volume visibility and performance**
- Stop treating one *material batch* as the visibility unit. Native
  geometry/rigid/skinned instances need stable per-instance bounds,
  scene revision and persistent GPU residency.
- Replace CPU per-frame vertex scanning and scene-wide hash checks with
  cached bounds, entity revision and batch visibility history.
- **Implemented** on both APIs: HiZ culling candidate/indirect GPU buffers
  now start at 64 and grow geometrically to actual scene demand after the
  completed frame fence. Optional allocation failure disables culling only.
- Still pending: per-instance GPU capacity/residency and compacted work lists
  instead of allocating one indirect command for every material batch.
- Build GPU compacted indirect lists using prefix-sum/append counters where
  supported; batch PSO/material descriptors. Per-draw ExecuteIndirect still
  carries CPU command-submission overhead.
- Validate appearing/disappearing objects, transparent/masked occluders,
  moving skinned meshes, depth bias, thin walls and fast camera pans.
- Benchmark reproducibly: same scene/settings, **median/p95/p99 GPU frame time**,
  render pass timing, command count, visible/culled instances, VRAM.

**P1 — GBuffer/deferred**
- Dedicated depth-prepass where beneficial, velocity and object-ID attachment
  ownership, stencil classification, masked foliage and dynamic decals.
- Material function and YMAT layered outputs to every applicable geometry
  category; validate actual white/untextured spots via Asset Manager / VFS.
- GPU tiled/clustered light list generation from depth bounds with overflow
  handling and correct render graph barriers.

**P2 — PostFX/lighting parity**
- Screen-space reflections and fallback probes; volumetric lighting/fog;
  robust temporal AO/denoising; local-shadow atlas; DOF/motion blur;
  calibrated exposure/tonemap and transparent compositing.
- Distinct GPU acceptance scenes for each effect and D3D12–Vulkan A/B output.

## 4. Build and test

From `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`:

```powershell
cmake --build out/build --target northstarcpp_render_vulkan northstarcpp_render_d3d12 --parallel 2
ctest --test-dir out/build -R "northstarcpp_(vulkan|d3d12)_(gbuffer_aux|hiz_occlusion)_hardware" --output-on-failure
```

Optional conservative visibility controls (off by default):

```powershell
$env:NORTHSTARCPP_ENABLE_HIZ = "1"
$env:NORTHSTARCPP_ENABLE_HIZ_CULL = "1"
$env:NORTHSTARCPP_ENABLE_D3D12_HIZ = "1"
$env:NORTHSTARCPP_ENABLE_D3D12_HIZ_CULL = "1"
$env:NORTHSTARCPP_GBUFFER_VERSION = "2"
```

**No claim of production FPS improvement** before the large-scene GPU profile.
**No dist replacement/commit/push** was performed as part of this audit.
