# NorthStarCpp — Built-in Renderer Shaders

All **authored renderer-internal shaders** are stored here, organized by
backend and **rendering subsystem**, rather than next to C++ implementation
files. The manifest is the central, machine-verifiable source catalog:
[shader_manifest.json](shader_manifest.json).

## Vulkan (GLSL/SPIR-V)

| Folder | Renderer system | Authored shaders |
| --- | --- | --- |
| `vulkan/core/` | Camera/primitive draws | `basic.vert`, `basic.frag` |
| `vulkan/picking/` | GPU entity-ID picking | `pick_id.frag` |
| `vulkan/world/` | World surfaces and forward CSM | `world.vert`, `world.frag` |
| `vulkan/materials/` | Material Graph, PBR, GPU skinning | `material.vert`, `material.frag`, `material_skin.comp` |
| `vulkan/deferred/` | GBuffer creation and lighting | `deferred_primitive.vert`, `deferred_gbuffer.frag`, `deferred_resolve.vert`, `deferred_resolve.frag` |
| `vulkan/shadows/` | CSM, PCF and PCSS | `deferred_shadow.vert`, `shadow_pcss_filter.glsl` |
| `vulkan/occlusion/` | Hi-Z depth pyramid | `hiz_reduce.comp` |
| `vulkan/ssao/` | Screen-space occlusion | `deferred_ssao.frag` |
| `vulkan/postfx/` | Bloom, luminance and composition | `deferred_bloom.frag`, `deferred_luminance.frag`, `deferred_composite.frag` |
| `vulkan/temporal/` | Motion-vector buffer | `deferred_velocity.frag` |
| `vulkan/ui/` | Independent GPU UI overlay | `ui_overlay.vert`, `ui_overlay.frag` |
| `vulkan/vfx/` | Compute particle simulation/collision | `vfx_particles_compute.comp`, `vfx_particles_depth_collision.comp` |

GLSL source files include the canonical PCSS library using
`#include "shadow_pcss_filter.glsl"`. All native Vulkan generators pass
the shadow directory via `glslc -I`; the runtime shaderc Material Graph
uses the **same GLSL inserted into its in-memory fragment source**.

## D3D12 and D3D11 (HLSL)

| Folder | Renderer system |
| --- | --- |
| `d3d12/deferred/` | Deferred lighting and G-buffer resolve |
| `d3d12/materials/` | PBR material shader |
| `d3d12/shadows/` | Directional shadow caster |
| `d3d12/temporal/` | Camera motion vectors |
| `d3d12/postfx/` | Bloom, HDR tonemapping and FXAA |
| `d3d12/editor/` | Analytic grid shared with D3D11 |
| `d3d12/occlusion/` | Hi-Z compute reference |
| `d3d12/vfx/` | VFX compute programs |
| `d3d12/core/` | D3D12 primitive graphics shader |
| `d3d12/ui/` | D3D12 native UI compositor |
| `d3d11/core/` | D3D11 standard primitive shader |
| `d3d11/sky/` | D3D11 authored sky shader |
| `d3d11/characters/` | D3D11 skinned character shader |

The authored HLSL once embedded as `R"(...)"` inside
`modules/render/shared/*_hlsl.hpp` is now extracted here.
The original exported C++ shader names and header paths remain stable;
`tools/generate_d3d12_embedded_hlsl.py` updates **only the raw shader bodies**
from this catalog. HLSL once embedded directly inside renderer `.cpp`
is now exported by the single generated
`modules/render/shared/generated/renderer_inline_shaders.hpp`.

### Source ownership and build pipeline

```text
builtInShaders/
  shader_manifest.json
  vulkan/<system>/*.vert,*.frag,*.comp,*.glsl
       |
       +-- tools/dev/embed_vulkan_forward_fog_shaders.py
       |   -> modules/render/vulkan/shader_spirv.hpp
       +-- tools/generate_vulkan_material_spirv.py
       |   -> modules/render/vulkan/material_spirv.hpp
       +-- tools/generate_vulkan_deferred_spirv.py
       |   -> modules/render/vulkan/deferred_spirv.hpp
       +-- tools/generate_vulkan_ui_spirv.py
           -> modules/render/vulkan/ui_overlay_spirv.hpp

  d3d12/<system>/*.hlsl
       +-- tools/generate_d3d12_embedded_hlsl.py
       |   -> modules/render/shared/*_hlsl.hpp
       +-- tools/generate_inline_renderer_hlsl.py
           -> modules/render/shared/generated/renderer_inline_shaders.hpp
  d3d11/<system>/*.hlsl
       +-- tools/generate_inline_renderer_hlsl.py
           -> modules/render/shared/generated/renderer_inline_shaders.hpp
```

CMake tracks the authored source folders via `CONFIGURE_DEPENDS`, generates
each target output from **one dedicated writer** and makes provider DLLs
depend on the corresponding embed targets.

### Rules for adding a shader

1. Place it in the backend's correct subsystem directory.
2. Register its `api`, `system`, `path` and `stage` in the manifest.
   For generated HLSL, also record the corresponding generated header/symbol.
3. Add its compile variant and output symbol to the relevant Python generator.
4. Update the Render Graph/descriptor contract and add source + hardware QA.
5. Run `python tools/builtin_shaders.py` and rebuild the provider.

Do **not** edit generated C++ headers directly. Their symbol names are
internal provider API and must remain stable for clean builds.

### Intentional exclusions

- `resources/sharedAssets/shaders/` contains **project/VFS-facing assets**
  (sky, particle assets and script-facing shaders). Those are **not** renderer
  built-ins and remain under sharedAssets for project authoring and modding.
- `tests/shaders/` are test fixtures, not engine runtime shaders.
- `modules/render/shared/*.hpp` contains provider-neutral C++ math,
  resource and Render Graph contracts. Those remain C++ headers; only their
  embedded HLSL bodies are authored here.
