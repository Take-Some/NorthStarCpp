# RED4 MultilayerMask import adapter (2026-11-21)

## Status

NorthStarCpp now resolves WolvenKit-exported RED4 .masklist manifests and their
ordered layer images through the shared AssetStore VFS. Native XML YMAT and
inherited Material Instance JSON both use the same loader and CPU-baked PBR
material layer compositor. D3D11, D3D12 and Vulkan receive the existing PBR
map ABI: the GPU shading providers have not been modified.

This does NOT decode binary CR2W .mlmask containers. It also does not parse
RED4 .mlsetup/.mltemplate or reproduce proprietary microblend, vertex masks,
or per-instance GPU procedural multilayered shaders.

## Format

WolvenKit export:

    Materials/steel.masklist
    Materials/steel_layers/steel_0.png
    Materials/steel_layers/steel_1.png

Contents of Materials/steel.masklist (one image per line):

    steel_layers/steel_0.png
    steel_layers/steel_1.png

YMAT Layer attributes:

    mask="Materials/steel.masklist@1" mask_channel="r"

Material Instance JSON layer override:

    {
      "schema":1,
      "parent":"Materials/base.ymat@steel",
      "overrides":{"layers":[{
        "id":"steel",
        "mask_texture":"Materials/steel.masklist@1",
        "mask_channel":"r",
        "opacity":0.8
      }]}
    }

References are virtual and relative to mounted VFS paths; images within a
masklist are resolved relative to the directory containing the manifest.
A .masklist@N selector uses a zero-based index. The exported RED4 list is
limited to 20 entries (0 through 19), independently of NorthStar's native
material stack which is stored as a dynamic vector. Invalid paths and indices
raise validation errors. Export PNG for predictable Windows WIC compatibility;
binary .mlmask, DDS and TGA are not automatically converted.

Manifests are cached for the lifetime of a MaterialLoadSession transaction.
The PBR result is precomputed on material load, not recomposed every frame.
This is not a replacement for dynamic per-instance GPU layers, which will need
a bindless/descriptor-indexed texture layout, per-instance layer data, and
culling-compatible draw grouping.

## Verification

Built target northstarcpp_runtime and three targeted tests with CMake / Ninja
under Windows/MINGW64. CTest passed:
- northstarcpp_red4_masklist
- northstarcpp_multilayer_pbr
- northstarcpp_material_resources

These are parser, PBR composition and VFS/material integration acceptance
tests, NOT native CR2W decoder or GPU shader image-parity/performance tests.
