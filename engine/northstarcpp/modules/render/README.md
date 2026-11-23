# NorthStarCpp Renderer — System Map

This tree contains the native C++ provider implementations and their
provider-neutral C++ contracts. **Authored shaders** live separately at
[`../../builtInShaders/`](../../builtInShaders/README.md).

## Source layout

```text
modules/render/
  README.md
  shared/                           <- cross-provider C++ contracts and generated
                                       HLSL string headers (stable include paths)
  vulkan/
    vulkan.cpp                      <- provider factory / Render ABI
    renderer_private.hpp            <- native device/graph state
    renderer_device.cpp             <- Vulkan device and descriptor lifecycle
    renderer_frame.cpp              <- frame scheduling and command submission
    *_spirv.hpp                     <- GENERATED shader bytes, not authored shader
    systems/
      core/                         <- pipeline caches
      deferred/                     <- MRT GBuffer, deferred lighting/Render Graph
      shadows/                      <- CSM, PCSS/PCF
      occlusion/                    <- Hi-Z pyramid
      ssao/                         <- screen-space AO
      temporal/                     <- motion vectors
      postfx/                       <- HDR, exposure, bloom, film look
      materials/                    <- YMAT/Material Graph, hot reload, skinning
      world/                        <- terrain/world surfaces
      picking/                      <- sync/async entity picking
      ui/                           <- independent game UI composition
      diagnostics/                  <- frame diagnostics
  d3d12/
    d3d12.cpp                       <- provider factory / Render ABI
    renderer_private.hpp
    renderer_device.cpp
    renderer_frame.cpp
    systems/
      deferred/ shadows/ postfx/ temporal/
      materials/ geometry/ resources/ scene/
      picking/ ui/ diagnostics/ presentation/
  d3d11/
    d3d11.cpp                       <- compatibility provider / Render ABI
    renderer_private.hpp
    renderer_device.cpp
    renderer_frame.cpp
    systems/
      geometry/ materials/ resources/ sky/
      lighting/ world/ picking/ ui/
```

## Ownership and architecture rules

1. **Backend entrypoints** stay at the provider root and implement the same
   Render ABI. Only provider-facing orchestration belongs there.
2. **System translations units** belong to `systems/<system>/`; keep
   postprocessing, shadows, materials, occlusion, geometry and UI independent.
3. **Stable private headers** remain in each provider root. Their include
   paths are set explicitly in CMake so moving a system translation unit
   does not duplicate headers or change ABI contracts.
4. **Shared C++ contracts** (GBuffer semantic layouts, Render Graph planning,
   CSM math, GPU resource residency and temporal history) remain in
   `shared/`, preserving includes in the Editor, runtime, tests and plugins.
5. **Authored shader source** belongs under `builtInShaders/` by backend and
   system, never alongside C++ translation units.
6. **Generated embedded shaders** may remain at stable original include
   paths (`*_spirv.hpp`, `*_hlsl.hpp`,
   `renderer_inline_shaders.hpp`), but their real source is
   `builtInShaders/`. Do not hand-edit those headers.
7. **No shader compilation duplication**: one generator per output,
   each with explicit CMake dependencies, plus GPU regression tests.

## Validation commands

Run from the repository root:

```powershell
python tools/builtin_shaders.py
python tools/generate_d3d12_embedded_hlsl.py --check
python tools/generate_inline_renderer_hlsl.py --check

cmake --build out/build --target northstarcpp_render_vulkan `
    northstarcpp_render_d3d12 northstarcpp_render_d3d11 `
    northstarcpp_editor_qt northstarcpp_player --parallel 3

ctest --test-dir out/build -R "builtin_shader_layout|embedded_hlsl_catalog|inline_hlsl_catalog|vulkan_sky_material_glsl_contract" --output-on-failure
```

### Future architecture boundaries

Do not conflate **Hi-Z pyramid generation** with completed GPU occlusion.
The full culling path still needs visibility history, conservative bounding
tests, compute-generated indirect command buffers and measured draw-call
reduction. Similarly, full local-light shadows, alpha-tested foliage shadow
casters and temporal denoising require separate render passes and QA.
This directory structure exposes those subsystems without asserting that
unfinished pipelines have production parity.
