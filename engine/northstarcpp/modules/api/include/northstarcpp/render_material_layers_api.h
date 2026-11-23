// Provider-neutral native GPU multilayer PBR contract (C ABI v2).
#pragma once
#include <northstarcpp/render_rigid_instances_api.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_MATERIAL_LAYER_TEXTURE_SLOTS 6u
#define NORTHSTARCPP_MATERIAL_LAYER_BASE_COLOR 0u
#define NORTHSTARCPP_MATERIAL_LAYER_NORMAL 1u
#define NORTHSTARCPP_MATERIAL_LAYER_ROUGHNESS 2u
#define NORTHSTARCPP_MATERIAL_LAYER_METALLIC 3u
#define NORTHSTARCPP_MATERIAL_LAYER_EMISSIVE 4u
#define NORTHSTARCPP_MATERIAL_LAYER_MASK 5u
#define NORTHSTARCPP_MATERIAL_BLEND_MIX 0u
#define NORTHSTARCPP_MATERIAL_BLEND_ADD 1u
#define NORTHSTARCPP_MATERIAL_BLEND_MULTIPLY 2u
// ABI element is 64 bytes; shader buffer stride must match.
typedef struct NorthStarMaterialLayerParams {
    float base_color[4];
    float factors[4]; // roughness, metallic, opacity, reserved
    float uv[4];      // scale_u, scale_v, offset_u, offset_v
    uint32_t flags[4]; // mask channel, blend, reserved, reserved
} NorthStarMaterialLayerParams;
typedef struct NorthStarMaterialLayerTextureArray {
    const uint8_t* rgba8;
    uint32_t width,height,slices;
    uint64_t data_bytes;
} NorthStarMaterialLayerTextureArray;
typedef struct NorthStarMaterialLayerStack {
    const NorthStarMaterialLayerParams* params;
    uint32_t layer_count,reserved;
    NorthStarMaterialLayerTextureArray textures[NORTHSTARCPP_MATERIAL_LAYER_TEXTURE_SLOTS];
} NorthStarMaterialLayerStack;
typedef struct NorthStarRigidLayerInstance {
    NorthStarRigidInstance rigid;
    const NorthStarMaterialLayerStack* stack; // null = legacy material
    const NorthStarMaterialLayerParams* overrides; // optional
    uint32_t override_count,reserved;
} NorthStarRigidLayerInstance;
#define NORTHSTARCPP_RENDER_RIGID_LAYERS_ABI 2u
#define NORTHSTARCPP_RENDER_RIGID_LAYERS_MODULE_ABI 0x52474c02u
typedef struct NorthStarRenderRigidLayersApi {
    uint32_t abi_version,struct_size;
    int (*set_instances_v2)(void*,const NorthStarRigidLayerInstance*,uint32_t);
} NorthStarRenderRigidLayersApi;
#ifdef __cplusplus
}
static_assert(sizeof(NorthStarMaterialLayerParams)==64u);
#endif
