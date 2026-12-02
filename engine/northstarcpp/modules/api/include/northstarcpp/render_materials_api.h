// NorthStarCpp 2026 — provider-overridable UV/PBR material rendering ABI.
// Optional extension to engine.render ABI 5; no change to existing triangle API.
// Host retains source pointers; set_batches must copy needed vertices/texels.
#pragma once
#include <northstarcpp/render_plugin.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_MATERIALS_ABI 1u
#define NORTHSTARCPP_RENDER_MATERIALS_MODULE_ABI 0x524d5401u
// Complex, multi-part vehicle assets may use hundreds of distinct
// material definitions. All providers allocate bounded descriptor pools.
// Material batch count is bounded only by 32-bit descriptor indexing.
// Vulkan/D3D12 allocate their descriptor pools for actual scene demand.
#define NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES (UINT32_MAX / 5u)
// 500k covers one high-resolution character and equipped geometry
// (Abby YDD uses 377655 indexed material vertices); remains a bounded
// per-frame GPU allocation across all providers.
// This is the 32-bit D3D12 vertex buffer view addressability boundary,
 // not a quality preset. The actual residency and allocations are dynamic.
 // uint32_t vertex_count and 32-byte material vertices constrain one upload
 // to < 4 GiB; hardware allocation failure remains a recoverable error.
#define NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES (UINT32_MAX / 32u)
#define NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS 5u
typedef struct NorthStarMaterialVertex {
    float x,y,z;
    float nx,ny,nz;
    float u,v;
} NorthStarMaterialVertex;
typedef struct NorthStarMaterialTexture {
    const uint8_t* rgba8;   // tightly packed RGBA8, top-left origin
    uint32_t width,height;
    uint32_t data_bytes;
} NorthStarMaterialTexture;
// Optional tagged use of the existing reserved word; older callers use zero.
// Unknown tags must retain standard PBR. No struct size/ABI change.
#define NORTHSTARCPP_CHARACTER_SHADING_TAG 0x4e530000u
#define NORTHSTARCPP_WATER_SHADING_TAG (NORTHSTARCPP_CHARACTER_SHADING_TAG+6u)
#define NORTHSTARCPP_RIGID_MATERIAL_TAG 0x52460000u
#define NORTHSTARCPP_RIGID_MATERIAL_ALPHA_MASK 0x00000001u
#define NORTHSTARCPP_RIGID_MATERIAL_FOLIAGE_WIND 0x00000002u
#define NORTHSTARCPP_RIGID_MATERIAL_INTERACTIVE_GRASS 0x00000004u
#define NORTHSTARCPP_RIGID_MATERIAL_ALPHA_SHIFT 8u
static inline uint32_t northstar_material_shading_model(uint32_t tag) {
    return (tag>=NORTHSTARCPP_CHARACTER_SHADING_TAG+1u &&
            tag<=NORTHSTARCPP_WATER_SHADING_TAG)
        ? tag-NORTHSTARCPP_CHARACTER_SHADING_TAG : 0u;
}
typedef struct NorthStarMaterialBatch {
    const NorthStarMaterialVertex* vertices;
    uint32_t vertex_count;  // triangles; no separate index buffer
    float base_color[4];    // linear RGB and alpha
    float metallic;         // 0..1
    float roughness;        // 0..1
    uint32_t unlit;
    uint32_t reserved;
    // 0=albedo(sRGB), 1=normal(linear), 2=roughness(linear),
    // 3=metallic(linear), 4=emissive(sRGB). Empty textures use nullptr.
    NorthStarMaterialTexture textures[NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS];
} NorthStarMaterialBatch;
typedef struct NorthStarRenderMaterialsApi {
    uint32_t abi_version;
    // Clears on count=0. Replaces all authored material draws for next frame.
    // Returning 0 means incompatibility/error; host must not silently
    // flatten textured material geometry into old colored triangles.
    int (*set_batches)(void* renderer,const NorthStarMaterialBatch* batches,
                       uint32_t count);
} NorthStarRenderMaterialsApi;
typedef const NorthStarRenderMaterialsApi*
    (*NorthStarRenderGetMaterialsApi)(uint32_t requested_version);
// ABI v2: first-class compiled Material Graph and per-instance alpha policy.
// The v1 interface remains available independently. The host supplies only
// graph expressions generated from whitelisted graph nodes; providers must
// independently validate bounded text and compile/cache variants.
#define NORTHSTARCPP_RENDER_MATERIALS_V2_ABI 2u
#define NORTHSTARCPP_RENDER_MATERIALS_V2_MODULE_ABI 0x524d5402u
typedef struct NorthStarMaterialBatchV2 {
    NorthStarMaterialBatch material;
    const char* graph_hlsl_defines;
    uint32_t graph_hlsl_bytes;
    uint32_t blend_mode; // 0=opaque, 1=masked, 2=translucent
    float alpha_cutoff;
    float opacity;
    uint32_t reserved[2];
} NorthStarMaterialBatchV2;
typedef struct NorthStarRenderMaterialsApiV2 {
    uint32_t abi_version;
    int (*set_batches_v2)(void* renderer,const NorthStarMaterialBatchV2* batches,
                          uint32_t count);
} NorthStarRenderMaterialsApiV2;
typedef const NorthStarRenderMaterialsApiV2*
    (*NorthStarRenderGetMaterialsApiV2)(uint32_t requested_version);
#ifdef __cplusplus
}
#endif
