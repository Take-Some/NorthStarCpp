// NorthStar Material Batch GPU profiling — opt-in diagnostic ABI.
// Only submitted opaque authored material draws (not skinned/layered/sky).
// A GPU timestamp delta encloses the draw command and query overhead;
// it is not shader ALU time, total material cost, or an FPS prediction.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_MATERIAL_TIMING_ABI 1u
#define NORTHSTARCPP_RENDER_MATERIAL_TIMING_MODULE_ABI 0x524d5403u
#define NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES 32u
#define NORTHSTARCPP_MATERIAL_TIMING_PASS_GBUFFER 1u
#define NORTHSTARCPP_MATERIAL_TIMING_PASS_FORWARD 2u
typedef struct NorthStarMaterialTimingSample {
    // Stable FNV-1a hash of a VFS material reference; zero if absent.
    uint64_t material_id_hash;
    // Stable FNV-1a shader variant fingerprint; not native PSO pointer.
    uint64_t pso_variant_hash;
    uint32_t batch_index;
    uint32_t vertex_count;
    uint32_t pass_kind;
    uint32_t valid;
    double gpu_ms;
} NorthStarMaterialTimingSample;
typedef struct NorthStarMaterialTimingReport {
    uint32_t struct_size;
    uint32_t valid;
    uint32_t scope_count;
    uint32_t truncated; // Authored batches not measured after scope budget
    uint64_t timestamp_frequency_hz;
    NorthStarMaterialTimingSample scopes[NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES];
} NorthStarMaterialTimingReport;
typedef struct NorthStarRenderMaterialTimingApi {
    uint32_t abi_version;
    uint32_t struct_size;
    // Returns the latest completed snapshot; valid is zero before one exists
    // or after a completed frame with no measured draws. Scope metadata must
    // describe the same submission as its query values. A provider may wait;
    // polling providers can return the prior snapshot while work is pending.
    int (*read)(void* renderer,NorthStarMaterialTimingReport* result);
} NorthStarRenderMaterialTimingApi;
#ifdef __cplusplus
}
#endif
