# NorthStarCpp renderer: built-in shader and C++ system refactor
Date: 2026-11-21

## Completed
- Moved 40 authored built-in shaders to `engine/northstarcpp/builtInShaders/`:
  24 Vulkan GLSL/compute, 13 D3D12 HLSL, 3 D3D11 HLSL.
- Catalog: `builtInShaders/shader_manifest.json` with a validated backend/system map.
- Moved 57 native C++ translation units into `modules/render/{vulkan,d3d12,d3d11}/systems/<subsystem>/` (22+24+11).
- Retained Render ABI bootstrap, device/frame orchestration and private headers at stable provider roots.
- Extracted 8 raw HLSL sources from shared `*_hlsl.hpp`; extracted 5 additional inline HLSL sources from C++ renderer methods.
- Added independent generated-SPIR-V/HLSL jobs in CMake; no two generators own the same C++ header.
- Repaired Vulkan editor preview API callback encapsulation and the duplicate CMake source entry.
- Updated Sky, Weather and Frame QoS source-path tests.

## Architecture docs
- `engine/northstarcpp/builtInShaders/README.md`: backend/system folder map, source-of-truth rules and generators.
- `engine/northstarcpp/modules/render/README.md`: C++ provider/system ownership and build commands.

## Verified
- Build PASS: D3D11, D3D12, Vulkan, Qt Editor and Player.
- CTest PASS: 16/16 shader catalog, Sky GLSL, GPU PCSS/CSM, fog, VFX, Qt Landscape and Vulkan Validation tests.
- Direct full GPU Device Probe PASS on NVIDIA Quadro RTX 4000: all three providers.
- Git diff whitespace check PASS (only unrelated Windows LF/CRLF warnings).

## Migration note
Two earlier flat Vulkan shader sources reappeared during migration. The byte-identical deferred source duplicate was removed. A differing old PCSS GLSL implementation was preserved under `docs/render/builtin_shaders_migration/vulkan_shadow_pcss_filter.glsl.legacy.txt` before removing the obsolete active file.

Project-facing `resources/sharedAssets/shaders/` was **not** moved: these remain VFS game assets, not native renderer internals. Tests and generated shader headers keep stable include paths.

No commit, push or production dist replacement performed. This is an architecture/maintainability change, not a claim of FPS improvement or completed Hi-Z indirect GPU occlusion.
