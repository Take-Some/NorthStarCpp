// NorthStarCpp
// Author: Kayla Verner
// Updated: 2026

#include <northstarcpp/collision_queries.hpp>
#include <northstarcpp/geometry.hpp>
#include <northstarcpp/core/math_standalone.h>
#include <northstarcpp/core/world_space.hpp>
#include <northstarcpp/core/spatial_math.hpp>
#include <northstarcpp/core/render_matrix_bridge.hpp>
#include <northstarcpp/core/world_origin.hpp>
#include <type_traits>
#include <northstarcpp/geometry_utils.h>
#include <northstarcpp/strings_functions.h>
#include <northstarcpp/buffer_string.h>
#include <northstarcpp/fs_path.h>
#include <cstring>

#include <limits>
#include <stdexcept>

static_assert(NORTHSTARCPP_PLATFORM_WINDOWS);
static_assert(NORTHSTARCPP_PLATFORM_WINDOWS_64 == (sizeof(void*) == 8));

int main()
{
    using namespace northstarcpp::math;

    // One canonical math ABI, independently exercised through the original smoke test.
    static_assert(sizeof(float3) == 3 * sizeof(float));
    static_assert(sizeof(float4x4) == 16 * sizeof(float));
    static_assert(sizeof(quaternion) == 4 * sizeof(float));
    static_assert(std::is_same_v<northstarcpp::core::f32, float>);
    static_assert(!std::is_convertible_v<northstarcpp::core::EntityId, northstarcpp::core::AssetId>);
    static_assert(conventions::row_vectors && conventions::translation_in_fourth_row);
    static_assert(conventions::to_radians(180.0) > 3.14159 && conventions::to_radians(180.0) < 3.14160);
    if (northstarcpp::core::EntityId{} || !northstarcpp::core::EntityId{1} ||
        northstarcpp::core::EntityId{3} == northstarcpp::core::EntityId{4})
        return 101;
    WorldPosition const origin{10000000000.0, -5000000000.0, 7500000000.0};
    WorldPosition const target{10000000003.0, -4999999998.0, 7500000005.0};
    auto const local = local_from_world(target, origin);
    if (!local || !local->similar(float3(3.f, 2.f, 5.f)))
        return 102;
    auto const roundtrip = world_from_local(*local, origin);
    if (!roundtrip || roundtrip->x != target.x || roundtrip->y != target.y || roundtrip->z != target.z)
        return 103;
    if (local_from_world({std::numeric_limits<double>::infinity(), 0.0, 0.0}, origin))
        return 104;

    // Shared double-precision CSM vector operations; no private Vulkan math.
    const double3 axis_a{1.,0.,0.},axis_b{0.,0.,1.};
    const auto cross_axis=cross(axis_a,axis_b);
    if (cross_axis.x!=0. || cross_axis.y!=-1. || cross_axis.z!=0. ||
        dot(axis_a,axis_b)!=0. || !finite(unit(double3{3.,4.,0.})))
        return 105;
    const auto zero_fallback=unit(double3{0.,0.,0.});
    if(zero_fallback.x!=0. || zero_fallback.y!=1. || zero_fallback.z!=0.)
        return 106;
    const auto normalized=unit(float3{3.f,4.f,0.f});
    if(!similar(normalized.magnitude(),1.f))return 107;
    const auto space_translation=create_translation(float3{2.f,3.f,5.f});
    const auto matrix_bytes=row_major_bytes(space_translation);
    const std::array<float,4> probe{7.f,11.f,13.f,1.f};
    auto const hlsl_clip=clip_from_row_major(matrix_bytes,probe);
    auto const glsl_clip=clip_from_glsl_column_major_bytes(matrix_bytes,probe);
    for(std::size_t i=0;i<4;++i)
        if(hlsl_clip[i]!=glsl_clip[i])return 108;
    if(hlsl_clip[0]!=9.f || hlsl_clip[1]!=14.f ||
       hlsl_clip[2]!=18.f || hlsl_clip[3]!=1.f)
        return 109;
    if(!similar(translation(space_translation),float3{2.f,3.f,5.f}))
        return 110;
    WorldOrigin authority(origin);
    auto const first_origin=authority.snapshot();
    if(first_origin.revision!=0 || first_origin.position.x!=origin.x)
        return 111;
    if(authority.publish_rebased(target,5))return 112;
    const auto published=authority.publish_rebased(target,0);
    if(!published || published->revision!=1 ||
       !authority.snapshot().revision ||
       authority.publish_rebased(origin,0))
        return 113;
    if(local_components_from_world(target,origin)!=std::optional<std::array<float,3>>({3.f,2.f,5.f}))
        return 114;

    float3 const small(1.e-20f, -2.e-20f, 3.e-20f);
    if (!similar(normalize_precise(small), normalize(float3(1.f, -2.f, 3.f))))
        return 1;

    float3 up, right;
    float3 const direction(1.f, 0.f, 0.f);
    generate_orthonormal_basis(direction, up, right);
    if (!similar(up.magnitude(), 1.f) || !similar(right.magnitude(), 1.f)
        || !is_zero(dot_product(up, right)) || !is_zero(dot_product(direction, right)))
        return 2;

    auto const translation = create_translation(float3(1.f, 2.f, 3.f));
    auto const identity = mul4x3(translation, invert4x3(translation));
    if (!similar(float3(identity.c.x, identity.c.y, identity.c.z), float3(0.f, 0.f, 0.f)))
        return 3;

    rectangle<float2_pod> const bounds(float2(1.f, 2.f), float2(4.f, 6.f));
    if (!similar(bounds.volume(), 12.f) || !similar(table_sin(90), 1.f))
        return 4;

    using namespace northstarcpp::geometry;
    auto valid_indices = [](PrimitiveView const& view, std::size_t arity) {
        if (!view.vertex_count || !view.index_count || view.index_count % arity)
            return false;
        for (std::size_t i = 0; i < view.index_count; ++i)
            if (view.indices[i] >= view.vertex_count)
                return false;
        return true;
    };
    for (auto shape : {SolidPrimitive::cube, SolidPrimitive::rectangle, SolidPrimitive::cone,
                       SolidPrimitive::cylinder, SolidPrimitive::ellipsoid})
        if (!valid_indices(primitive(shape), 3))
            return 5;
    for (auto shape : {WirePrimitive::box, WirePrimitive::rectangle, WirePrimitive::cone,
                       WirePrimitive::ellipsoid, WirePrimitive::ellipse})
        if (!valid_indices(primitive(shape), 2))
            return 6;

    auto const cube = make_mesh(SolidPrimitive::cube, {2.f, 3.f, 4.f}, translation);
    if (cube.vertices.size() != 8 || cube.indices.size() != 36 ||
        !similar(cube.vertices.front(), float3(-1.f, 5.f, -1.f)))
        return 7;
    auto const ring = make_ring(2.f, 1.f, 8);
    if (ring.vertices.size() != 16 || ring.indices.size() != 48 ||
        !similar(ring.vertices[1], float3(3.f, 0.f, 0.f)) ||
        ring.indices.back() != 0)
        return 8;

    auto const torus = make_torus(3.f, 1.f, 256, 256, translation);
    if (torus.vertices.size() != 65536 || torus.indices.size() != 6 * 65536 ||
        !similar(torus.vertices.front(), float3(5.f, 2.f, 3.f)) ||
        torus.indices[torus.indices.size() - 2] != 0 || torus.indices.back() != 255)
        return 9;
    try {
        make_torus(3.f, 1.f, 257, 256, translation);
        return 10;
    } catch (std::invalid_argument const&) {
    }

    aabb box;
    box.min = {-1.f, -1.f, 4.f};
    box.max = {1.f, 1.f, 6.f};
    using northstarcpp::collision::ray_box_entry;
    auto const hit = ray_box_entry(box, {1.f, 0.f, 0.f}, {0.f, 0.f, 2.f}, 2.f);
    auto const reverse = ray_box_entry(box, {0.f, 0.f, 7.f}, {0.f, 0.f, -1.f}, 2.f);
    auto const inside = ray_box_entry(box, {0.f, 0.f, 5.f}, {1.f, 0.f, 0.f}, 0.f);
    if (!hit || *hit != 2.f || !reverse || *reverse != 1.f || !inside || *inside != 0.f)
        return 11;
    if (ray_box_entry(box, {2.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 10.f) ||
        ray_box_entry(box, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 3.f) ||
        ray_box_entry(box, {0.f, 0.f, 5.f}, {0.f, 0.f, 0.f}, 10.f) ||
        ray_box_entry(box, {0.f, 0.f, 0.f}, {0.f, 0.f, std::numeric_limits<float>::quiet_NaN()}, 10.f))
        return 12;

    float4x4 identity_matrix;
    identity_matrix.identity();
    frustum const direct3d(identity_matrix, clip_depth::zero_to_one);
    frustum const legacy(identity_matrix);
    box.min = {-0.5f, -0.5f, -0.75f};
    box.max = {0.5f, 0.5f, -0.25f};
    if (direct3d.test_inexact(box) != intersection_outside ||
        legacy.test_inexact(box) != intersection_inside)
        return 13;
    box.max.z = 0.f;
    if (direct3d.test_inexact(box) != intersection_intersect)
        return 14;

    auto const projection = create_projection(pi_d4, 1.f, 0.1f, 250.f);
    frustum const perspective(projection, clip_depth::zero_to_one);
    box.identity();
    box.move({0.f, 0.f, 5.f});
    if (perspective.test_inexact(box) != intersection_inside)
        return 15;
    box.move({8.f, 0.f, 0.f});
    if (perspective.test_inexact(box) != intersection_outside)
        return 16;
    box.move({-8.f, 0.f, 250.f});
    if (perspective.test_inexact(box) != intersection_outside)
        return 17;

    // Verify the original, directly compiled foundation implementations.
    if (!northstarcpp::strings::compare_with_wildcards("engine_*","engine_scene") ||
        northstarcpp::strings::compare_insensitive("AbC","aBc")!=0)
        return 18;
    float parsed=0.f;
    if(!northstarcpp::strings::convert_string_to_number("12.5",&parsed) ||
       parsed!=12.5f) return 19;
    char text_data[128]{};
    northstarcpp::buffer_string text(text_data,128);
    text += "original foundation";
    text.make_uppercase();
    if(std::strcmp(text.c_str(),"ORIGINAL FOUNDATION")!=0)return 20;
    text.make_lowercase();
    if(std::strcmp(text.c_str(),"original foundation")!=0)return 21;
    auto portable=northstarcpp::fs::convert_to_portable("C:\\Engine\\Scene");
    if(std::strcmp(portable.c_str(),"C:/Engine/Scene")!=0)return 22;
    auto native=northstarcpp::fs::convert_to_native("C:/Engine/Scene");
    if(std::strcmp(native.c_str(),"C:/Engine/Scene")!=0)return 23;
    northstarcpp::geometry_utils::geom_vertices_type source_vertices;
    northstarcpp::geometry_utils::geom_indices_type source_indices;
    float4x4 original_transform;
    original_transform.identity();
    if(!northstarcpp::geometry_utils::create_cube(
           source_vertices,source_indices,original_transform,float3(2,3,4))
        || source_vertices.size()!=8 || source_indices.size()!=36)
        return 24;
    if(!northstarcpp::geometry_utils::create_torus(
           source_vertices,source_indices,original_transform,2.f,0.5f,12,12)
        || source_vertices.size()!=144 || source_indices.size()!=864)
        return 25;
    return 0;
}
