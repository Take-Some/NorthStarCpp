// Optional Jolt-owned vehicle passenger attachment (additive Physics ABI).
// The base Physics ABI 4 and Vehicle ABI 1 remain unchanged.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_ABI 1u
#define NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_MODULE_ABI 0x50484F01u
typedef struct NorthStarPhysicsVehicleOccupantsApi {
    uint32_t abi_version;
    uint32_t size;
    // Local seat position is relative to vehicle's authored bottom-center
    // origin. Attached pawn is removed from independent collision simulation.
    int (*attach)(void* world,uint32_t vehicle,uint32_t pawn,
                  const float seat_local_xyz[3],float seat_yaw);
    // Explicit safe egress in world coordinates. Fails without detaching when
    // destination overlaps solid collision geometry. Exit inherits v + omega x r.
    int (*exit)(void* world,uint32_t pawn,const float exit_world_xyz[3],
                float out_world_velocity_xyz[3]);
    // Returns 1 if attached, 0 if not, -1 for invalid pawn index.
    int (*attached)(void* world,uint32_t pawn);
} NorthStarPhysicsVehicleOccupantsApi;
#ifdef __cplusplus
}
#endif
