// Optional frame-interpolated Jolt vehicle snapshot. Additive Physics ABI.
#pragma once
#include <northstarcpp/physics_vehicle_plugin.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_ABI 1u
#define NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_MODULE_ABI 0x50564601u
typedef struct NorthStarPhysicsVehicleFrameApi {
    uint32_t abi_version;
    uint32_t size;
    int (*interpolated_pose)(void* world,uint32_t vehicle,
        NorthStarPhysicsVehiclePose* pose,float* alpha,uint64_t* tick);
} NorthStarPhysicsVehicleFrameApi;
#ifdef __cplusplus
}
#endif
