# NorthStarCpp — CSM, engine.sky, GPU picking, Vulkan command lifetime
Date: 2026-11-21
Workspace: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Status: targeted source fixes compiled, hardware A/B and full validation QA passed.

## Prior blockers and root causes

1. **Forward CSM had no pixel-level hardware comparison.** Earlier tests exercised GPU initialization and deferred CSM, not a controlled World Surface + shadow-casting scene.
2. **Static light-space vector:** Vulkan `renderer_csm.cpp` and D3D12 `cascaded_shadows.hpp` fitted sun cascades against hardcoded `(.45,.82,.35)`, while `engine.sky` supplies a moving solar vector. Deferred/forward lighting could use inconsistent directions.
3. **GPU picking:** The ID pipeline previously reused the fogged scene `basic.frag`. Atmospheric haze modified the RGBA8 object ID bits, leading to `hit=-1`.
4. **Vulkan command pool invalid reuse:** Async YMAT texture uploads used `command_pool_`, which frame `draw()` and synchronous ID picking reset without waiting for the independently fenced uploads. Validation reported `vkResetCommandPool(): command buffer ... is in use`.
5. **Additional validation findings:** Material Graph shaderc masked variants required `shaderDemoteToHelperInvocation` (not explicitly enabled), while translucent Material Graph forward shaders in a deferred frame lacked the existing CSM descriptor set 1.

## Changes

### CSM / engine.sky
- Vulkan `CsmUniform` extended with `sun_direction.xyzw` (world-to-sun direction and daylight factor); matrices, splits, and sunlight receivers all consume the same UBO, both forward and deferred.
- Source: `modules/render/vulkan/renderer_csm.cpp`, `renderer_private.hpp`, `deferred_resolve.frag`, `world.frag`, `material.frag`.
- D3D12 `build_shadow_cascades` accepts an authored sun vector with default for ABI/source compatibility; `renderer_frame.cpp` populates its provider-private `sun_light_direction` from `gpu_sky_uniforms`. HLSL `deferred_hlsl.hpp` reads the same 16-byte aligned sunlight constant at offset 416 of the existing constant buffer. No new public Render ABI.
- Both backends use a fallback light-space up axis near the zenith so a noon sun cannot yield a degenerate cross product.
- Daylight multiplier is zero for disabled/nighttime `engine.sky` sunlight; non-Sky projects retain the legacy default.
- Rebuilt both forward and deferred SPIR-V, including GBuffer/SSAO/HDR combinations.

### GPU-picking
- New `modules/render/vulkan/pick_id.frag` writes exact linear RGBA8 ID tokens without fog, lighting, gamma, or color grading.
- `renderer_device.cpp` uses a dedicated fragment shader module for `pick_pipeline_`; `renderer_private.hpp` owns its lifetime; generated `shader_spirv.hpp` embeds the compiled SPIR-V.

### Async GPU resource lifetime
- `material_transfer_pool_` separately owns per-upload command buffers and is not reset with the regular graphics frame pool.
- Each per-upload buffer and staging allocation is freed only once its own transfer fence signals. Cleanup/constructor/shutdown logic updated in Vulkan renderer modules.
- Device creation negotiates optional Vulkan 1.3 `shaderDemoteToHelperInvocation` for material graph masked variants.
- Deferred translucent Material Graph now binds the same CSM set at set 1 as regular forward material passes.

### Reproducible shader builds and QA
- `tools/dev/embed_vulkan_forward_fog_shaders.py` generates `pick_id_fragment` plus CSM-aware forward-world and Material Graph SPIR-V from authored GLSL.
- `tools/generate_vulkan_deferred_spirv.py` generates all deferred CSM shader variants.
- CMake targets `northstarcpp_embed_forward_csm` and `northstarcpp_embed_deferred_csm` guarantee regeneration on source changes.
- Added `tests/render_vulkan_shadow_ab.cpp` and hardware test `northstarcpp_vulkan_shadow_forward_ab_hardware`.
- Added `northstarcpp_vulkan_full_validation_hardware` to run the full Render ABI GPU probe with installed validation layer, not merely small smoke.
- Extended `tests/rendering/render_cascaded_shadows_smoke.cpp` to verify changing solar azimuth actually changes CSM matrices and the zenith case remains finite.

## Direct hardware acceptance — Quadro RTX 4000

The new Vulkan A/B fixture uses native BCn World Surfaces, a red ground cube receiver, a green caster cube, same camera/geometry/textures. It captures three full GPU RGBA8 frames from fresh Vulkan provider instances:

- `out/build/vulkan_shadow_ab_off.ppm`: CSM=0.
- `out/build/vulkan_shadow_ab_on.ppm`: CSM=1, original sun azimuth.
- `out/build/vulkan_shadow_sun_rotated.ppm`: CSM=1, rotated engine.sky sunlight.

The three 784×561 GPU readbacks were also converted to PNG for convenient
visual inspection:
- `out/build/vulkan_shadow_ab_off.png`: green caster on red receiver; no cast shadow.
- `out/build/vulkan_shadow_ab_on.png`: clear dark cast-shadow polygon on the receiver.
- `out/build/vulkan_shadow_sun_rotated.png`: same caster; cast-shadow polygon shifts with the new solar azimuth.

The rendered PNGs were inspected, confirming the A/B effect and shadow
movement visually in addition to the numeric readback thresholds.

Observed image metrics, from the executable's stdout:
- Total pixels: **439824**.
- Red ground receiver pixels compared: **221730**.
- Pixels darkened by CSM: **12139**.
- Sum of darkened red-channel steps: **1871545**.
- Receiver pixels changed after sun rotation: **17300**.

`northstarcpp_vulkan_shadow_forward_ab_hardware` PASS. This is a real two-factor GPU capture comparison, not a shader-only unit test.

Full validation probe executed with `VK_LAYER_PATH=C:/msys64/mingw64/bin`, `NORTHSTARCPP_VULKAN_VALIDATION=1`, `NORTHSTARCPP_ENABLE_VULKAN_DEFERRED=1`, `NORTHSTARCPP_ENABLE_VULKAN_CSM=1`, `NORTHSTARCPP_ENABLE_VULKAN_HDR=1`, `NORTHSTARCPP_GBUFFER_VERSION=2`: JSON `status=passed`, including GPU pick and async pick, GBuffer, textures, materials, skinned meshes and World Surfaces. No Vulkan Validation error was emitted. New CTest `northstarcpp_vulkan_full_validation_hardware` PASS.

The following targeted CTest set passed **11/11**:
- `northstarcpp_vulkan_shadow_forward_ab_hardware`
- `northstarcpp_vulkan_full_validation_hardware`
- `northstarcpp_vulkan_validation_hardware`
- `northstarcpp_device_probe_vulkan_hdr_world_hardware`
- `northstarcpp_vulkan_csm_gbuffer_2_ssao_1_hardware`
- `northstarcpp_vulkan_hdr_gbuffer_2_ssao_0_csm_1_hardware`
- `northstarcpp_d3d12_csm_hdr_hardware`
- `northstarcpp_d3d12_postfx_shadow_hardware`
- `northstarcpp_render_cascaded_shadows`
- `northstarcpp_terrain_authoring`
- `northstarcpp_qt_terrain_studio`

`render_vulkan.dll`, `render_d3d12.dll`, `northstarcpp_editor_qt.exe`, `northstarcpp_player.exe` verified present under `out/build`.

## Honest scope of acceptance

- The three requested blockers are **closed for the tested hardware fixtures**: CSM A/B change, animated solar azimuth, full Render ABI GPU picking and Vulkan command lifetimes under validation.
- This does **not** mean that every game/world combination has been visually signed off (large streaming landscapes, alpha-masked foliage casters, all material graphs, CSM cascade edge shimmering, frame pacing, zero-copy interop).
- Vulkan full validation test is registered when the MSYS2 Vulkan validation-layer manifest exists at the configured location; portability to other machines requires their Vulkan SDK/layer path.
- PPM artifacts are on the connected Windows machine, not automatically downloaded to ChatGPT sandbox.
- No `git add` / commit / push and no replacement of the production `dist` release performed.
