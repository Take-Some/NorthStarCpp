// Optional ABI: velocity of the support beneath the possessed Pawn.
// Physics provider remains the sole authority for moving-base detection.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_SUPPORT_MOTION_ABI 0x50534D01u
typedef struct NorthStarPhysicsSupportMotionApi {
    uint32_t abi_version;
    uint32_t size;
    // Returns 1 when a moving base is recognized. Returns 0 and zeroes
    // outputs for stationary ground or unsupported/airborne Pawns.
    // Horizontal values are metres per second, in world coordinates.
    int (*support_velocity)(void const* world, float* vx, float* vz);
} NorthStarPhysicsSupportMotionApi;
#ifdef __cplusplus
}
#endif
