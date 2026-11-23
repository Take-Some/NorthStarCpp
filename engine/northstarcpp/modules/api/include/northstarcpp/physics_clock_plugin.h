// NorthStarCpp — optional, provider-owned fixed simulation clock extension.
// Never infer completed physics substeps from a render-frame delta.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_CLOCK_ABI 0x50434C01u
typedef struct NorthStarPhysicsClockApi {
    uint32_t abi_version;
    uint32_t size;
    // A monotonically increasing substep counter, reset when world is created.
    // Call only on the simulation/world owner thread, after api.step succeeds.
    uint64_t (*completed_ticks)(void const* world);
    double (*fixed_step_seconds)(void const* world);
} NorthStarPhysicsClockApi;
typedef NorthStarPhysicsClockApi const*
    (*NorthStarPhysicsGetClockApi)(uint32_t requested_abi);
#ifdef __cplusplus
}
#endif
