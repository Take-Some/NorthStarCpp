#version 450
#extension GL_GOOGLE_include_directive : require

layout(location=0) in vec3 local_position;
layout(location=1) in vec2 input_uv;
layout(set=0,binding=6,std140) uniform NorthStarGpuSky {
    vec4 sun_dir;
    vec4 moon_dir;
    vec4 atmo;
    vec4 clouds;
    vec4 sky_flags;
    vec4 camera_world;
    vec4 wind_world;
    // Provider-private tail follows the unchanged Sky/water/terrain blocks.
    layout(offset=12672) vec4 foliage_frame; // seconds, radius, recovery, count
    vec4 foliage_trail[16]; // pawn feet XYZ, age seconds; newest first
} gpu_sky;
#define NS_FOLIAGE_TRAIL(i) gpu_sky.foliage_trail[i]
#include "foliage_deform.glsl"
layout(location=3) in vec4 world_row0;
layout(location=4) in vec4 world_row1;
layout(location=5) in vec4 world_row2;
layout(location=6) in vec4 world_row3;
layout(location=7) in vec4 foliage_bend_anchor;
layout(location=8) in vec4 foliage_gradient_height;
layout(location=9) in vec4 foliage_response;

#if NS_RIGID_SHADOW
layout(location=0) out vec2 shadow_uv;
layout(set=0,binding=0,std140) uniform ShadowMatrices {
    mat4 light_vp[3];
    vec4 cascade_splits;
} matrices;
layout(push_constant) uniform ShadowCascade { uint cascade_index; } push_data;
#else
layout(location=2) in vec3 local_normal;
layout(location=0) out vec2 vertex_uv;
layout(location=1) out vec3 vertex_normal;
layout(location=2) out vec4 vertex_tint;
layout(location=3) out vec4 vertex_params;
layout(location=4) out vec3 vertex_world;
layout(location=5) out vec3 vertex_eye_delta;
layout(push_constant) uniform RigidMaterial {
    vec4 eye;
    vec4 angles;
    vec4 projection;
    vec4 tint;
    vec4 params;
} push_data;
#endif

void main() {
    // The ABI stores row-vector transforms. GLSL constructs the transpose
    // directly from those rows and multiplies a column vector.
    mat4 world = mat4(world_row0, world_row1, world_row2, world_row3);
    vec4 position = world * vec4(local_position, 1.0);
#if NS_RIGID_SHADOW
    vec3 normal=vec3(0.,1.,0.); // Dead-code eliminated for depth-only output.
#else
    vec3 normal=mat3(world)*local_normal;
#endif
    if(foliage_gradient_height.w>0.) {
        NsFoliageResult foliage=ns_foliage_deform(local_position,position.xyz,normal,
            world_row3.xyz,foliage_bend_anchor,foliage_gradient_height,foliage_response,
            gpu_sky.foliage_frame);
        position.xyz=foliage.position;
        normal=foliage.normal;
    }
#if NS_RIGID_SHADOW
    shadow_uv=input_uv;
    gl_Position = matrices.light_vp[push_data.cascade_index] * position;
#else
    vec3 delta = position.xyz - push_data.eye.xyz;
    float horizontal = delta.x * push_data.angles.x - delta.z * push_data.angles.y;
    float forward_z = delta.x * push_data.angles.y + delta.z * push_data.angles.x;
    float vertical = delta.y * push_data.angles.z - forward_z * push_data.angles.w;
    float distance_z = delta.y * push_data.angles.w + forward_z * push_data.angles.z;
    float near_z = push_data.projection.z;
    float far_z = push_data.projection.w;
    gl_Position = vec4(horizontal * push_data.projection.x,
        -vertical * push_data.projection.y,
        (far_z * distance_z - far_z * near_z) / (far_z - near_z), distance_z);
    vertex_uv = input_uv;
    float normal_length = length(normal);
    vertex_normal = normal_length > 0.0 ? normal / normal_length : vec3(0.0);
    vertex_tint = push_data.tint;
    vertex_params = push_data.params;
    vertex_world = position.xyz;
    vertex_eye_delta=push_data.eye.xyz-position.xyz;
#endif
}
