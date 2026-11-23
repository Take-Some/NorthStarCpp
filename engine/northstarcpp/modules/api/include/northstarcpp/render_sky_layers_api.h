// NorthStar GPU Sky: opt-in authored cloud bands. C ABI, independent of renderer.
// Independent layer ABI. GPU Sky ABI v2 extends base uniforms to 112 bytes.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_SKY_LAYERS_ABI 1u
#define NORTHSTARCPP_RENDER_SKY_LAYERS_MODULE_ABI 0x53434c01u
#define NORTHSTARCPP_RENDER_CLOUD_LAYERS 3u
typedef struct NorthStarGpuCloudLayer {
    float geometry[4]; // bottomKm, topKm, coverage[0..1], density[0..4]
    float dynamics[4]; // downstream, rightward (each [-5,5]), scattering[0..4], enabled
} NorthStarGpuCloudLayer;
typedef struct NorthStarGpuCloudLayers {
    // SoA order matches HLSL cbuffer and Vulkan std140 arrays exactly.
    float geometry[NORTHSTARCPP_RENDER_CLOUD_LAYERS][4];
    float dynamics[NORTHSTARCPP_RENDER_CLOUD_LAYERS][4];
} NorthStarGpuCloudLayers;
typedef struct NorthStarRenderSkyLayersApi {
    uint32_t abi_version,struct_size;
    // Copies 96 bytes; NULL returns to legacy weather-driven sky.
    int (*set_layers)(void* renderer,const NorthStarGpuCloudLayers* layers);
} NorthStarRenderSkyLayersApi;
#ifdef __cplusplus
}
#endif
