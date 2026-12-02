// Optional foliage motion stream. Existing rigid, sky and renderer ABIs are unchanged.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_FOLIAGE_ABI 1u
#define NORTHSTARCPP_RENDER_FOLIAGE_MODULE_ABI 0x464F4C01u
typedef struct NorthStarRigidFoliageMotion {
    uint64_t mesh_key,entity_id;
    uint32_t first_index,reserved;
    // CPU samples the authoritative spatial wind and authored material response.
    float bend_anchor[4];       // world bend xyz, local root height
    float gradient_height[4];   // world height gradient xyz, inverse local height
    float response[4];          // max wind bend, contact enabled, stiffness, contact fraction
} NorthStarRigidFoliageMotion;
typedef struct NorthStarFoliageFrame {
    uint64_t pawn_entity_id;
    float foot[3];
    float delta_seconds;
    float simulation_seconds;
    uint32_t contact_enabled;
} NorthStarFoliageFrame;
typedef struct NorthStarRenderFoliageApi {
    uint32_t abi_version,struct_size;
    // Copies one bounded frame and a stream in the ORIGINAL set_instances order.
    // Each mesh/entity/section identity is checked before any GPU submission.
    // Call before the existing rigid set_instances/set_instances_v2 operation.
    int (*set_frame)(void*,const NorthStarFoliageFrame*,
                     const NorthStarRigidFoliageMotion*,uint32_t count);
} NorthStarRenderFoliageApi;
#ifdef __cplusplus
}
#endif
