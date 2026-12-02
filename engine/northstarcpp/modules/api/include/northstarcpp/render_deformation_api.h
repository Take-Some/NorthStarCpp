#pragma once
#include <northstarcpp/render_skinning_api.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_RENDER_DEFORMATION_ABI 1u
#define NORTHSTARCPP_RENDER_DEFORMATION_MODULE_ABI 0x44454601u
typedef struct NorthStarDeformRange {uint32_t start,count;} NorthStarDeformRange;
typedef struct NorthStarDeformEdge {uint32_t a,b;float rest;uint32_t pad;} NorthStarDeformEdge;
typedef struct NorthStarDeformTriangle {uint32_t a,b,c,pad;} NorthStarDeformTriangle;
typedef struct NorthStarDeformSection {
    uint32_t first_index,index_count;
    NorthStarMaterialBatch material;
} NorthStarDeformSection;
// Immutable sources borrowed only during registration.
typedef struct NorthStarDeformMesh {
    uint64_t mesh_key;
    const NorthStarSkinMaterialVertex* vertices;
    uint32_t vertex_count,joint_count;
    const uint32_t* indices;
    uint32_t index_count;
    const NorthStarDeformSection* sections;
    uint32_t section_count;
    const NorthStarDeformRange* groups;
    uint32_t group_count;
    const uint32_t* members;
    uint32_t member_count;
    const NorthStarDeformEdge* edges;
    uint32_t edge_count;
    const NorthStarDeformRange* colors;
    uint32_t color_count;
    const uint32_t* vertex_group;
    const NorthStarDeformRange* adjacency;
    const uint32_t* faces;
    uint32_t face_count;
    const NorthStarDeformTriangle* triangles;
    uint32_t triangle_count;
} NorthStarDeformMesh;
typedef struct NorthStarDeformPose {
    uint64_t mesh_key,entity_id;
    const float* palette;
    uint32_t joint_count;
    float world[16];
} NorthStarDeformPose;
typedef struct NorthStarDeformStats {
    uint64_t mesh_uploads,source_upload_bytes,palette_upload_bytes;
    uint64_t deformed_upload_bytes,compute_dispatches,indexed_draws;
    uint32_t active_instances,resident_meshes;
} NorthStarDeformStats;
typedef struct NorthStarRenderDeformationApi {
    uint32_t abi_version,struct_size;
    int (*begin_frame)(void*);
    int (*has_mesh)(void*,uint64_t);
    int (*register_mesh)(void*,const NorthStarDeformMesh*);
    int (*submit_pose)(void*,const NorthStarDeformPose*);
    int (*stats)(void*,NorthStarDeformStats*);
} NorthStarRenderDeformationApi;
// Optional indexed skin-only registration. Uses the existing deformation
// frame/pose/stats API; never changes the v1 structure or semantics.
#define NORTHSTARCPP_RENDER_RESIDENT_SKIN_ABI 1u
#define NORTHSTARCPP_RENDER_RESIDENT_SKIN_MODULE_ABI 0x52534b01u
typedef struct NorthStarResidentSkinSection {
    uint32_t first_index,index_count;
    NorthStarMaterialBatchV2 material;
} NorthStarResidentSkinSection;
typedef struct NorthStarResidentSkinMesh {
    uint64_t mesh_key;
    const NorthStarSkinMaterialVertex* vertices;
    uint32_t vertex_count,joint_count;
    const uint32_t* indices;
    uint32_t index_count;
    const NorthStarResidentSkinSection* sections;
    uint32_t section_count;
} NorthStarResidentSkinMesh;
typedef struct NorthStarRenderResidentSkinApi {
    uint32_t abi_version,struct_size;
    int (*register_mesh)(void*,const NorthStarResidentSkinMesh*);
} NorthStarRenderResidentSkinApi;
// Diagnostic read returns the latest completed sample and may synchronize.
// Polling providers retain the prior sample while GPU work is pending;
// consumers requiring a distinct sample must compare frame_serial.
#define NORTHSTARCPP_RENDER_RESIDENT_TIMING_ABI 1u
#define NORTHSTARCPP_RENDER_RESIDENT_TIMING_MODULE_ABI 0x52535401u
typedef struct NorthStarResidentTimingStats {
    uint64_t frame_serial;
    uint32_t active_instances,valid;
    double compute_gpu_ms,total_gpu_ms;
} NorthStarResidentTimingStats;
typedef struct NorthStarRenderResidentTimingApi {
    uint32_t abi_version,struct_size;
    int (*read)(void*,NorthStarResidentTimingStats*);
} NorthStarRenderResidentTimingApi;
// Experimental persistent cloth, using the resident frame and pose contract.
#define NORTHSTARCPP_RENDER_GPU_CLOTH_ABI 1u
#define NORTHSTARCPP_RENDER_GPU_CLOTH_MODULE_ABI 0x434c5401u
typedef struct NorthStarGpuClothMesh {
    NorthStarDeformMesh topology;
    const float* mobility; // group_count entries, 0=pin, 1=free
    const NorthStarResidentSkinSection* materials; // section_count entries
    float max_offset,compliance,gravity,damping,follow;
    uint32_t iterations;
} NorthStarGpuClothMesh;
typedef struct NorthStarGpuClothPose {
    NorthStarDeformPose skin;
    float dt;
    uint32_t reset;
} NorthStarGpuClothPose;
typedef struct NorthStarRenderGpuClothApi {
    uint32_t abi_version,struct_size;
    int (*register_mesh)(void*,const NorthStarGpuClothMesh*);
    int (*submit_pose)(void*,const NorthStarGpuClothPose*);
} NorthStarRenderGpuClothApi;
// Optional collision pose extension; the v1 cloth ABI is unchanged.
#define NORTHSTARCPP_RENDER_CLOTH_CONTACT_ABI 1u
#define NORTHSTARCPP_RENDER_CLOTH_CONTACT_MODULE_ABI 0x434c4301u
#define NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES 16u
typedef struct NorthStarGpuClothCapsule {
    float start[3],radius;
    float end[3],margin;
} NorthStarGpuClothCapsule;
typedef struct NorthStarGpuClothContactPose {
    NorthStarGpuClothPose cloth;
    const NorthStarGpuClothCapsule* capsules;
    uint32_t capsule_count;
} NorthStarGpuClothContactPose;
typedef struct NorthStarRenderClothContactApi {
    uint32_t abi_version,struct_size;
    int (*submit_pose)(void*,const NorthStarGpuClothContactPose*);
} NorthStarRenderClothContactApi;
#ifdef __cplusplus
}
#endif
