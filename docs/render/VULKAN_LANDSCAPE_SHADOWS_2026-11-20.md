# Vulkan Landscape shadows — implementation and QA (2026-11-20)

## Root cause
- D3D12 already implements directional 3-cascade shadows (CSM), including deferred resolve.
- Vulkan's CSM was used only in deferred rendering. When BCn World Surfaces were present, `renderer_frame.cpp` switched to forward rendering, bypassing shadow-map generation. `world.frag` and `material.frag` had no forward shadow receiver.
- `world.frag` previously used `abs(world_normal)` for lighting, which flattened contrast between sun-facing and opposite hill slopes. YMAT-less Landscape mesh vertices also all had the same color.

## Changes
- Reused the existing Vulkan CSM depth array, uniform matrices and `record_csm_pass` in the forward path: explicit synchronization2 transitions before and after depth capture, CSM descriptor set shared by world and material pipeline layouts.
- 3x3 PCF sampling implemented for Vulkan World Surfaces, default YMAT forward shading, and dynamically compiled Material Graph forward variants; ambient and moon are not shadowed by the sun CSM.
- Shadow-disabled shaders still have dedicated variants. Authored GLSL and embedded SPIR-V/Material Graph GLSL are kept synchronized by `tools/dev/embed_vulkan_forward_fog_shaders.py`, integrated into CMake build dependencies.
- Terrain no-YMAT preview now uses actual normals for directional slope shading; signed world normals restore visibly different light-facing slopes.
- Vulkan provider logs its shadow/deferred/forward state on startup.

## Verification
Build PASS: `northstarcpp_render_vulkan`, `northstarcpp_render_d3d12`, `northstarcpp_editor_qt`, `northstarcpp_player`.
Hardware GPU: Quadro RTX 4000. PASS: Vulkan hardware, Vulkan CSM GBuffer 1/2, Vulkan HDR+CSM, D3D12 CSM/HDR, D3D12 shadow/postfx. World foundation, Terrain Authoring and Qt Landscape smoke pass.

The extended Vulkan Device Probe reached `surfaces_gpu_readback=true`, but its overall result failed at GPU ID picking (`hit=-1`), including when CSM is disabled. Running with Vulkan validation reported `vkResetCommandPool(): command buffer is in use`. Thus **no full production forward-shadow visual/validation acceptance is claimed**.

## Remaining
- Direct same-scene pixel comparison between CSM on/off in the forward World Surface path and GPU duration monitoring.
- Make the sun light-space direction follow live `engine.sky` time-of-day rather than the current fixed CSM direction (.45,.82,.35); synchronize Vulkan/D3D12.
- Point/spot light shadows, alpha-masked casters, large-scene cascade stability, and investigation of independent picking/command-pool failures.

No commit, push, or replacement of production `dist` performed.
