// Optional GPU render-preview controls for editor A/B comparisons.
// Rendering ABI 5 is unchanged. Flags are per renderer instance, never global.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_PREVIEW_ABI 1u
#define NORTHSTARCPP_RENDER_PREVIEW_MODULE_ABI 0x50525601u
#define NORTHSTARCPP_PREVIEW_SHADOWS (1u << 0)
#define NORTHSTARCPP_PREVIEW_POSTFX (1u << 1)
#define NORTHSTARCPP_PREVIEW_EXPOSURE (1u << 2)
#define NORTHSTARCPP_PREVIEW_REFLECTIONS (1u << 3)
#define NORTHSTARCPP_PREVIEW_SKYLIGHT (1u << 4)
#define NORTHSTARCPP_PREVIEW_DIRECTIONAL (1u << 5)
#define NORTHSTARCPP_PREVIEW_ALL (NORTHSTARCPP_PREVIEW_SHADOWS | NORTHSTARCPP_PREVIEW_POSTFX | NORTHSTARCPP_PREVIEW_EXPOSURE | NORTHSTARCPP_PREVIEW_REFLECTIONS | NORTHSTARCPP_PREVIEW_SKYLIGHT | NORTHSTARCPP_PREVIEW_DIRECTIONAL)
typedef struct NorthStarRenderPreviewApi {
    uint32_t abi_version;
    uint32_t struct_size;
    // Only advertise features whose effective GPU shading can be changed.
    uint32_t (*capabilities)(void* renderer);
    // Must reject unknown bit positions. Flags are enabled/disabled bits.
    int (*set_enabled)(void* renderer,uint32_t enabled_flags);
    int (*get_enabled)(void* renderer,uint32_t* enabled_flags);
} NorthStarRenderPreviewApi;
#ifdef __cplusplus
}
#endif
