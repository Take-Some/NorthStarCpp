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
// Optional point-impulse extension. Original ragdoll ABI is unchanged.
// world_impulse is one impulse in N*s; hit_point is world-space metres.
#define NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_ABI 1u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_MODULE_ABI 0x50524401u
typedef struct NorthStarPhysicsRagdollDynamicsApi {
    uint32_t abi_version,size;
    int (*impulse_at)(void* world,uint64_t actor,uint32_t part,
        const float* world_impulse,const float* hit_point);
} NorthStarPhysicsRagdollDynamicsApi;
// Optional solver motor extension. All targets are parent-relative XYZW.
#define NORTHSTARCPP_PHYSICS_ACTIVE_RAGDOLL_ABI 1u
#define NORTHSTARCPP_PHYSICS_ACTIVE_RAGDOLL_MODULE_ABI 0x50415201u
typedef struct NorthStarRagdollMuscle {
    float frequency_hz,damping_ratio,torque_nm;
    float swing_normal_rad,swing_plane_rad,twist_min_rad,twist_max_rad;
} NorthStarRagdollMuscle;
typedef struct NorthStarRagdollMotorTarget {
    float rotation[4];
    float strength; // [0,1], zero disables both motors
} NorthStarRagdollMotorTarget;
typedef struct NorthStarPhysicsActiveRagdollApi {
    uint32_t abi_version,size;
    int (*configure)(void*,uint64_t,const NorthStarRagdollMuscle*,uint32_t);
    int (*drive)(void*,uint64_t,const NorthStarRagdollMotorTarget*,uint32_t);
    int (*disable)(void*,uint64_t);
} NorthStarPhysicsActiveRagdollApi;
// Shape is local to the original joint frame; constraint anchor is the child
// joint in world space. No change to the original part/pose ABI.
#define NORTHSTARCPP_PHYSICS_RAGDOLL_GEOMETRY_ABI 1u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_GEOMETRY_MODULE_ABI 0x50524501u
typedef struct NorthStarRagdollGeometry {
    float center[3],axis[3]; // local capsule center and longitudinal axis
    float twist[3],plane[3]; // world constraint frame, orthonormal
} NorthStarRagdollGeometry;
typedef struct NorthStarRagdollMassState {
    float center[3],velocity[3],mass;
    float support[3],support_velocity[3];
    uint32_t supported; // provider-confirmed support (Jolt: positive solved normal impulse)
} NorthStarRagdollMassState;
typedef struct NorthStarPhysicsRagdollGeometryApi {
    uint32_t abi_version,size;
    int (*create)(void*,uint64_t,const NorthStarRagdollPart*,const NorthStarRagdollGeometry*,uint32_t);
    int (*observe)(const void*,uint64_t,NorthStarRagdollMassState*,uint32_t);
} NorthStarPhysicsRagdollGeometryApi;
// Solver telemetry: normal impulses over one fixed tick, not estimates.
// All points are world coordinates; normal points from support into segment.
#define NORTHSTARCPP_PHYSICS_RAGDOLL_CONTACT_ABI 1u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_CONTACT_MODULE_ABI 0x50524301u
#define NORTHSTARCPP_RAGDOLL_CONTACT_LIMIT 512u
typedef struct NorthStarRagdollContact {
    uint32_t part,support_body;
    float point[3],normal[3],support_velocity[3];
    float normal_impulse_ns,friction,step_seconds;
} NorthStarRagdollContact;
typedef struct NorthStarPhysicsRagdollContactApi {
    uint32_t abi_version,size;
    int (*read)(const void*,uint64_t,NorthStarRagdollContact*,uint32_t,uint32_t*);
} NorthStarPhysicsRagdollContactApi;
#define NORTHSTARCPP_PHYSICS_RAGDOLL_STEP_ABI 2u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_STEP_MODULE_ABI 0x50525302u
typedef struct NorthStarRagdollStepSite {
    float origin[3],normal[3],clearance;
    uint32_t support_body;
} NorthStarRagdollStepSite;
typedef struct NorthStarPhysicsRagdollStepApi {
    uint32_t abi_version,size;
    int (*site)(const void*,uint64_t,uint32_t,const float*,NorthStarRagdollStepSite*);
    int (*servo)(void*,uint64_t,uint32_t); // explicit load-bearing spring mode
} NorthStarPhysicsRagdollStepApi;
// Synchronous callback at the world barrier before each actual solver tick.
// No callback on render-only frames, no callback on Jolt worker threads.
#define NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_ABI 1u
#define NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_MODULE_ABI 0x50464301u
typedef void (*NorthStarPhysicsFixedCallback)(void*,float);
typedef struct NorthStarPhysicsFixedCallbackApi {
    uint32_t abi_version,size;
    int (*set)(void*,NorthStarPhysicsFixedCallback,void*);
} NorthStarPhysicsFixedCallbackApi;
#define NORTHSTARCPP_PHYSICS_RAGDOLL_AUDIT_ABI 1u
#define NORTHSTARCPP_PHYSICS_RAGDOLL_AUDIT_MODULE_ABI 0x50524101u
typedef struct NorthStarRagdollJointAudit {
    uint32_t part;
    float anchor_error_m,angular_limit_error_rad,target_limit_error_rad;
} NorthStarRagdollJointAudit;
typedef struct NorthStarPhysicsRagdollAuditApi {
    uint32_t abi_version,size;
    int (*read)(const void*,uint64_t,NorthStarRagdollJointAudit*,uint32_t);
} NorthStarPhysicsRagdollAuditApi;
// Read-only kinematic pose clearance; separate from the motor ABI.
#define NORTHSTARCPP_PHYSICS_RECOVERY_PROBE_ABI 1u
#define NORTHSTARCPP_PHYSICS_RECOVERY_PROBE_MODULE_ABI 0x50525001u
typedef struct NorthStarRagdollRecoveryProbe {
    float depth_m,upward_correction_m;
    uint32_t blocked,part;
} NorthStarRagdollRecoveryProbe;
typedef struct NorthStarPhysicsRecoveryProbeApi {
    uint32_t abi_version,size;
    int (*probe)(const void*,uint64_t,const NorthStarRagdollPartPose*,uint32_t,NorthStarRagdollRecoveryProbe*);
} NorthStarPhysicsRecoveryProbeApi;
#ifdef __cplusplus
}
#endif
