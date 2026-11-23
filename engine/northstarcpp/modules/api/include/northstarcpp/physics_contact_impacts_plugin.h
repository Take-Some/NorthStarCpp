// Optional provider-neutral *estimated* pre-solve impact telemetry.
// Jolt OnContactAdded is invoked before constraint solving; never label these
// values as final solver impulses. Main physics ABI remains unchanged.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_IMPACTS_ABI 1u
#define NORTHSTARCPP_PHYSICS_IMPACTS_MODULE_ABI 0x50484901u
typedef struct NorthStarPhysicsImpactEvent {
    uint32_t first_index,second_index;
    float point[3];                // world metres
    float estimated_normal_impulse_ns; // approximate kg*m/s
    float normal_approach_speed_mps;
    float estimated_energy_j;       // approximate energy available for damage
} NorthStarPhysicsImpactEvent;
typedef struct NorthStarPhysicsImpactsApi {
    uint32_t abi_version;
    uint32_t size;
    uint32_t (*drain)(void* world,NorthStarPhysicsImpactEvent* out,uint32_t capacity);
} NorthStarPhysicsImpactsApi;
#ifdef __cplusplus
}
#endif
