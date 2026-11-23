# Renderer(8) reference audit and NorthStarCpp rendering iteration

Date: 2026-11-21
Scope: connected repository at C:\Users\Kayla\Documents\NorthStar\NorthStarCpp.

## Read-only reference

User-provided renderer(8).zip: 289 entries (6,737,324 uncompressed bytes). Representative architectural references were reviewed: renderer/Deferred/{DeferredConfig.h,GBuffer.h}, renderer/Lights/TiledLightingSettings.h, renderer/RenderPhases/RenderPhaseCascadeShadows.h, renderer/SSAO.h, renderer/occlusion.h, renderer/Entities/InstancedEntityRenderer.h. Reference architecture: four MRT plus depth/stencil, multi-technique AO and bilateral down/up sampling, tiled light shading, cascaded shadow variants, Hi-Z occlusion, and batching/LOD for instancing. No third-party source code was copied into NorthStarCpp.

## Implemented in native NorthStar code

1. **PCSS adaptive cascade budgets:** Shared PcssSettings supports NORTHSTARCPP_PCSS_CASCADE_LOD (default 1). Near keeps selected quality (medium 12-blocker+16-filter; high 16+24), middle uses one quality tier lower, far uses 3x3 PCF. Flag at packed std140 float4 in Vulkan CSM UBO and at 16-byte-aligned offset 448 of the existing D3D12 512-byte deferred CBV. Shared Vulkan shadow_pcss_filter.glsl and D3D12 deferred_hlsl.hpp have equivalent budgets. Disabled setting retains previous full-PCSS behavior.
2. **GBuffer performance/debug:** Optional NORTHSTARCPP_GBUFFER_NORMAL_SNORM8=1 switches normal+roughness MRT from R16G16B16A16_FLOAT to R8G8B8A8_SNORM on D3D12, and corresponding Vulkan formats. Baseline default remains 16F. Geometry and material PSOs, SRVs, and D3D12 transient aliasing are format-consistent. GBuffer v2 payload drops from 24 to 20 bytes/pixel before alignment and depth buffer; 1920x1080 nominal saving ~7.9 MiB for one MRT allocation. Shared debug values 15 tile_light_density and 16 cascade_index; Vulkan and D3D12 deferred resolve visualize them; Vulkan debug name handling now uses GetEnvironmentVariableA and shared parser.
3. **CPU lighting classification:** tiled_lights.hpp now precomputes per-light world-space positions relative to camera, range and global flags once per cache miss instead of once for each tile; conservative tile classification and overflow behavior remain unchanged.
4. **GPU color QA robustness:** Vulkan BC1/BC5 hardware selector test now checks dominant channel rather than a fixed >85 channel brightness threshold. The old check failed with id=1 RGB=(0,0,48) in SDR even for baseline RGBA16F; this was a false attribution to SNORM8. HDR+GBuffer v2+CSM with normal F16 and SNORM8 each passed the full GPU provider probe.

## Verified GPU results (Quadro RTX 4000)

- Vulkan GPU shadow PCF vs PCSS A/B and hardware validation: PASS before and after adaptive cascade changes.
- D3D12 PBR caster/receiver PCSS A/B, shadow-depth diagnostics and tile/cascade visualizations: PASS.
- D3D12 GBuffer F16 vs SNORM8, lit PBR receiver: **0.005/255 mean RGB absolute error** over 402,759 compared channel values in this limited fixture. Do not extrapolate to complex microfacet/glossy materials.
- D3D12 live PCSS vs PCF: 2,785 changed receiver pixels with GBuffer v2 and adaptive LOD; 8,524 changed pixels CSM vs no shadows; debug visualizations changed 279,797 values.
- D3D12 p50/p95 GPU hardware timing (20 post-warmup samples each, quality 3, intentionally large penumbra):
  - Full frame PCF: 2.3997 / 2.4188 ms; PCSS: 2.8881 / 4.3255 ms.
  - Deferred PCF: 0.3830 / 0.3871 ms; PCSS: 0.5241 / 0.5370 ms.
  - PCSS has a measured cost; the adaptive cascade sample budget is an optimization, not a demonstrated FPS gain in a full game.
- Final combined validation passed **11/11 CTest tests** with Vulkan Validation enabled: GPU shadow PCSS A/B for both APIs, reference-pipeline/tiled-light/PCSS settings, Vulkan normal 16F/SNORM8 in SDR/HDR (four permutations), full Vulkan validation, and Qt Landscape studio. D3D12 packed-normal GPU A/B passed after adding GBuffer v2 and image error assertion.

## Diagnostic modes

NORTHSTARCPP_GBUFFER_DEBUG=tile_lights visualizes candidate count per screen tile; 64+ overflow appears magenta. NORTHSTARCPP_GBUFFER_DEBUG=csm_cascades visualizes split ranges. Options are supported in Vulkan and D3D12. Earlier debug modes include albedo, normal, roughness, metallic, emissive, depth, AO, and shadow.

## Known constraints / next milestones

1. Full SDR/HDR × RGBA16F/RGBA8_SNORM Vulkan regression is now confirmed: all four hardware CTest fixtures pass (full GPU provider probe with GBuffer v2 + CSM, including BCn surfaces and GPU picking). The older absolute luminance selector assertion was replaced by an exposure-independent dominant-channel test; fully black and incorrect selector colors still fail.
2. No production A/B benchmark on the same streamed large city/landscape has been run. Avoid claiming a real FPS gain from smaller GBuffer or cascade LOD until comparable GPU p50/p95/p99 and 1% low data exist.
3. No full GPU Hi-Z occlusion pyramid/occlusion dispatch implemented. Follow-up: depth prepass, conservative max/min depth pyramid, object bounds tests, occlusion history and indirect draw culling.
4. No full deferred decal MRT resolve, per-light point/spot shadow atlas, shadow temporal denoiser, or foliage alpha-tested caster parity introduced in this iteration.
5. No commit, push or release dist replacement requested or performed.

## Manual activation

PowerShell in repository root:

```powershell
$env:NORTHSTARCPP_GBUFFER_VERSION="2"
$env:NORTHSTARCPP_GBUFFER_NORMAL_SNORM8="1"
$env:NORTHSTARCPP_ENABLE_PCSS="1"
$env:NORTHSTARCPP_PCSS_CASCADE_LOD="1"
$env:NORTHSTARCPP_PCSS_QUALITY="2"
.\out\build\northstarcpp_editor_qt.exe
```

For maximum precision leave GBUFFER_NORMAL_SNORM8 unset or set it to 0. For the renderer material debug use NORTHSTARCPP_GBUFFER_DEBUG=tile_lights or csm_cascades, then restart or recreate provider as appropriate. Shader and CPU changes remain in working tree.
