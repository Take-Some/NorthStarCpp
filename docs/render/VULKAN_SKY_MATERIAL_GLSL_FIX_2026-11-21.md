# Vulkan GPU Sky Material Graph — undeclared gpu_sky fix
Date: 2026-11-21

## User-visible error

```text
GPU VIEWPORT UNAVAILABLE
Vulkan Material Graph GLSL validation failed:
northstar-material-graph.frag:132: 'gpu_sky': undeclared identifier
northstar-material-graph.frag:132: 'atmo': unknown swizzle selection
```

## Root cause

`Renderer::material_graph_pipeline()` composes a runtime GPU Sky shader by adding `#define NS_GPU_SKY 1` and inserting the globally shared `resources/sharedAssets/shaders/sky/atmosphere.glsl` before `material.frag::main()`. The shared shader references `gpu_sky.atmo`, `gpu_sky.sun_dir`, `gpu_sky.layer_geometry`, etc., but the authored fragment shader did not declare `gpu_sky`. Vulkan already bound the correct native sky UBO to `set=0,binding=6`, containing a 96-byte `NorthStarGpuSkyUniforms` and 96-byte `NorthStarGpuCloudLayers`. The failure was the shader/descriptor contract, not missing Sky resources.

## Fix

- `engine/northstarcpp/modules/render/vulkan/material.frag`: declares `layout(set=0,binding=6,std140) uniform NorthStarGpuSky { ... } gpu_sky;` under `#ifdef NS_GPU_SKY` with six base `vec4` fields plus three layer geometry and dynamics `vec4` arrays.
- The same shader now actually calls `ns_render_gpu_sky(normalize(vertex_world),vertex_tint)` in its Sky variant and produces correct forward output or an unlit GBuffer target triplet.
- `renderer_materials.cpp`: compile-time static assertions on base uniform sizes and offsets so future ABI drift fails compilation.
- `renderer_private.hpp`, `renderer_materials.cpp`, `renderer_csm_draw.cpp`: the GPU fullscreen sky batch is marked `is_sky` and excluded from the three CSM cascades' caster passes.
- `tools/dev/embed_vulkan_forward_fog_shaders.py`: regenerated embedded `material_spirv.hpp` and forward CSM variants from the updated authored GLSL.

## Regression tests

New files:
- `tests/render_vulkan_sky_material_smoke.cpp` — creates a real Vulkan renderer through the provider ABI, sets live `NorthStarGpuSkyUniforms`, creates a `NorthStarSky` asset and draws/captures an actual GPU Sky frame. Two CTest permutations: `northstarcpp_vulkan_sky_material_deferred_0_hardware` and `northstarcpp_vulkan_sky_material_deferred_1_hardware` (CSM enabled in deferred mode).
- `tests/vulkan_sky_material_glsl_smoke.py` — checks embedded material/Sky GLSL parity and GLSLc-validates four permutations: Sky forward, Sky forward+CSM, Sky GBuffer, Sky GBuffer+CSM.
- `engine/northstarcpp/CMakeLists.txt`: registers new hardware and GLSL contract CTest targets.

Build PASS: `northstarcpp_render_vulkan`, `northstarcpp_editor_qt`, `northstarcpp_player`.

With installed Vulkan validation layer (`VK_LAYER_PATH=C:/msys64/mingw64/bin`, `NORTHSTARCPP_VULKAN_VALIDATION=1`): **6/6 PASS**:
```text
northstarcpp_vulkan_sky_material_glsl_contract         PASS
northstarcpp_vulkan_sky_material_deferred_0_hardware    PASS
northstarcpp_vulkan_sky_material_deferred_1_hardware    PASS
northstarcpp_vulkan_shadow_forward_ab_hardware          PASS
northstarcpp_vulkan_full_validation_hardware            PASS
northstarcpp_qt_terrain_studio                          PASS
```

## User verification

Close all existing Qt Editor processes to release the loaded old DLL, then launch:
```text
C:\Users\Kayla\Documents\NorthStar\NorthStarCpp\out\build\northstarcpp_editor_qt.exe
```
Make sure the renderer uses the freshly built `out/build/render_vulkan.dll`; open the same scene with `engine.sky` and GPU Viewport. Dynamic NS_GPU_SKY should compile, and the atmosphere should render instead of disabling the viewport.

**Limits:** hardware fixture tests pass, but the exact user's Qt Editor scene was not interactively operated or screenshot-validated. No commit/push and no production `dist` replacement.
