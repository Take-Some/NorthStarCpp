#pragma once
// Optional Endorphin control-ownership exchange between Jolt Pawn and ragdoll.
// Runs at a physics simulation barrier, without changing the Physics ABI.
#include <stdint.h>
#include <northstarcpp/physics_ragdoll_plugin.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_RAGDOLL_MOTOR_ABI 1u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_MOTOR_MODULE_ABI 0x504D5201u
typedef struct NorthStarPhysicsRagdollMotorApi {
    uint32_t abi_version, size;
    // Keep the original Pawn allocated but sensor-only and motionless.
    // Ragdoll becomes the sole dynamic collision response source.
    int (*suspend)(void* world,uint64_t actor,uint32_t pawn_index);
    // Restore only when supported by ground and when a full Pawn shape
    // fits into the target position. On failure the ragdoll stays active.
    int (*restore)(void* world,uint64_t actor,uint32_t pawn_index,
                   float target_x,float target_y,float target_z);
    uint32_t (*is_suspended)(const void* world,uint64_t actor);
    // Non-mutating, collision-checked world-space recovery plan.
    // Source is the latest physical pelvis position. The target feet
    // is projected onto an upward-facing Jolt support plane.
    int (*plan_getup)(const void* world,uint64_t actor,uint32_t pawn_index,
                      float pelvis_x,float pelvis_y,float pelvis_z,
                      float* feet_xyz);
    // Freeze/unfreeze dynamic ragdoll limbs as kinematic sensors during
    // authored get-up. The original Pawn stays suspended until commit.
    int (*set_recovery)(void* world,uint64_t actor,int enabled);
    // The authored skeleton remains authoritative during kinematic
    // get-up, including the physical head used by Player.eye().
    int (*submit_recovery_pose)(void* world,uint64_t actor,
        const NorthStarRagdollPartPose* body_poses,uint32_t count);
} NorthStarPhysicsRagdollMotorApi;
#ifdef __cplusplus
}
#endif
