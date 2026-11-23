// Endorphin native Jolt ragdoll extension (optional Physics ABI).
// Rigid-body data is in physics world metres; joint indices are parent-first.
// No C++ types cross the shared-library boundary.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_RAGDOLL_ABI 1u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_MODULE_ABI 0x50524701u
#define NORTHSTARCPP_RAGDOLL_MAX_PARTS 32u
typedef struct NorthStarRagdollPart {
    uint32_t parent_index;   // UINT32_MAX for root
    float position[3];       // physics-world body centre, metres
    float rotation[4];       // unit quaternion XYZW
    float radius;            // capsule radius
    float half_length;       // capsule cylinder half-height
    float mass;              // kg (positive)
} NorthStarRagdollPart;
typedef struct NorthStarRagdollPartPose {
    float position[3],rotation[4],velocity[3];
} NorthStarRagdollPartPose;
typedef struct NorthStarPhysicsRagdollApi {
    uint32_t abi_version,size;
    // Creation is atomic: on failure, no ragdoll bodies are retained.
    int (*create)(void* world,uint64_t actor,
                  const NorthStarRagdollPart* parts,uint32_t count);
    int (*destroy)(void* world,uint64_t actor);
    int (*read)(const void* world,uint64_t actor,
                NorthStarRagdollPartPose* poses,uint32_t capacity);
    int (*impulse)(void* world,uint64_t actor,const float* world_impulse);
} NorthStarPhysicsRagdollApi;
#ifdef __cplusplus
}
#endif
