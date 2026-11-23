// Predictive native GPU layered texture upload (optional engine.render API).
// Does not change the original six-slot PBR material ABI or source fidelity.
#pragma once
#include <northstarcpp/render_material_layers_api.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_LAYER_PREWARM_ABI 1u
#define NORTHSTARCPP_RENDER_LAYER_PREWARM_MODULE_ABI 0x4c505701u
typedef struct NorthStarLayerPrewarmTexture {
    NorthStarMaterialLayerTextureArray image;
    uint32_t slot; // 0..5; selects sRGB/linear GPU format
    uint32_t reserved;
} NorthStarLayerPrewarmTexture;
typedef struct NorthStarLayerPrewarmStats {
    uint32_t struct_size;
    uint32_t ready, pending;
    uint64_t submitted_bytes; // actual row-padded staging bytes this call
    uint64_t upload_budget_bytes;
} NorthStarLayerPrewarmStats;
typedef struct NorthStarRenderLayerPrewarmApi {
    uint32_t abi_version, struct_size;
    // Borrowed source spans MUST remain alive and unchanged until GPU-ready,
    // cancellation by project reset, or renderer destruction. No white
    // placeholders or texture decimation may be substituted.
    // Executes at most budget_bytes of GPU staging copies per invocation.
    // A single image row is a minimum unit; caller budget >= 64 KiB.
    int (*submit)(void* renderer, NorthStarLayerPrewarmTexture const* images,
                  uint32_t count, uint64_t budget_bytes,
                  NorthStarLayerPrewarmStats* stats);
} NorthStarRenderLayerPrewarmApi;
#ifdef __cplusplus
}
#endif
