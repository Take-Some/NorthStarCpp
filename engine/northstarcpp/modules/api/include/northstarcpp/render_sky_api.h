// Provider-neutral GPU Sky uniforms; ABI v2 adds world-space wind.
// No per-frame texture recreation: only CPU-to-GPU uniform data changes.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_SKY_ABI 4u
#define NORTHSTARCPP_RENDER_SKY_MODULE_ABI 0x534b5904u
#define NORTHSTARCPP_RENDER_SKY_FRAME_ABI 3u
#define NORTHSTARCPP_RENDER_SKY_FRAME_MODULE_ABI 0x534b4603u
#define NORTHSTARCPP_GPU_ATMOSPHERE_FEATURES 256u
#define NORTHSTARCPP_GPU_LIGHTNING_SOURCES 256u

typedef struct NorthStarGpuSkyUniforms {
    float sun_direction[4];    // xyz unit vector, w authored aerial fog density
    float moon_direction[4];   // xyz unit vector; w=weather lightning flash [0,1]
    float atmosphere[4];      // daylight, haze, sun intensity, moon intensity
    float cloud[4];           // coverage, speed, continuous wind phase >=0, moon illumination
    float flags[4];           // enabled, sun enabled, moon enabled, cloud enabled
    // Additive ABI v1 tail: authoritative camera origin for world-anchored
    // volumetric density. Older providers can consume the first 80 bytes.
    float camera_world[4];    // xyz metres (GPU provider supplies); w=convective cloud profile [0,1]
    float wind_world[4];      // ABI v2: accumulated wind X/Z in km, speed m/s, gust
    float lightning_origin[4]; // legacy primary source
    // ABI v4. 256 authored features, plus independently active light sources.
    // Geometry: centre XZ km, reciprocal radii (cell) or normal/width (front).
    // Weather: coverage, convection, rain, signed strength (front negative).
    float spatial_meta[4]; // feature count, light count, background coverage, convection
    float spatial_geometry[NORTHSTARCPP_GPU_ATMOSPHERE_FEATURES][4];
    float spatial_weather[NORTHSTARCPP_GPU_ATMOSPHERE_FEATURES][4];
    float lightning_sources[NORTHSTARCPP_GPU_LIGHTNING_SOURCES][4];
} NorthStarGpuSkyUniforms;

typedef struct NorthStarRenderSkyApi {
    uint32_t abi_version;
    uint32_t struct_size;
    // May be called every game frame; validates and copies fixed-size uniforms.
    // Does not create/replace textures or wait for GPU queues.
    int (*set_uniforms)(void* renderer,const NorthStarGpuSkyUniforms* uniforms);
} NorthStarRenderSkyApi;

// Optional Sky frame extension. The v2 uniforms remain a supported prefix.
typedef struct NorthStarGpuCelestialUniforms {
    float latitude_sine;
    float latitude_cosine;
    float sidereal_angle;  // radians, [-pi, pi]
    float star_density;    // 0 disables the star field
} NorthStarGpuCelestialUniforms;

typedef struct NorthStarRenderSkyFrameApi {
    uint32_t abi_version;
    uint32_t struct_size;
    int (*set_frame)(void* renderer,const NorthStarGpuSkyUniforms* uniforms,
                     const NorthStarGpuCelestialUniforms* celestial);
} NorthStarRenderSkyFrameApi;
#ifdef __cplusplus
}
#endif
