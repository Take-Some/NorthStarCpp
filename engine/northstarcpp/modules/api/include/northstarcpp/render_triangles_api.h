// NorthStarCpp - optional geometry extension to the versioned render ABI.
// Copyright (C) 2026 Kayla's Systems - Kayla Verner.
#pragma once
#include <northstarcpp/render_plugin.h>

// Keeps render ABI 5 unchanged; older providers need not implement this API.
#define NORTHSTARCPP_RENDER_TRIANGLES_ABI 1u
#define NORTHSTARCPP_RENDER_TRIANGLES_MODULE_ABI 0x52445401u
typedef struct NorthStarRenderTriangleVertex {
    float x, y, z;
    uint32_t rgb;
} NorthStarRenderTriangleVertex;
// RGB24 retains its legacy meaning. The reserved A1..AF high-byte range
// explicitly encodes linear emissive radiance multipliers 2..16.
// Legacy providers ignore the reserved byte and display ordinary RGB.
static inline float northstarcpp_triangle_radiance_scale(uint32_t rgb) {
    const uint32_t tag=rgb>>24;
    return (tag&0xf0u)==0xa0u ? 1.f+(float)(tag&15u) : 1.f;
}
static inline uint32_t northstarcpp_triangle_emissive_rgb(uint32_t rgb,uint32_t multiplier) {
    const uint32_t level=multiplier>16u?15u:multiplier>1u?multiplier-1u:0u;
    return (rgb&0xffffffu)|(level?((0xa0u|level)<<24):0u);
}
typedef struct NorthStarRenderTrianglesApi {
    uint32_t abi_version;
    // The provider MUST COPY supplied vertices before returning.
    // count == 0 and vertices == nullptr clears geometry for the next frame.
    // Vertices are world-space, already triangulated, and colored per vertex.
    int (*set_triangles)(void* renderer, const NorthStarRenderTriangleVertex* vertices,
                         uint32_t count);
} NorthStarRenderTrianglesApi;
typedef const NorthStarRenderTrianglesApi*
    (*NorthStarRenderGetTrianglesApi)(uint32_t requested_version);
