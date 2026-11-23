// NorthStarCpp — ABI-preserving adapter for legacy World Foundation geometry.
// Vec3d/Vec3f are storage DTOs, NOT competing vector implementations.
// All world/f32 conversions are delegated to canonical Core Math functions.
#pragma once
#include <northstarcpp/world_foundation.hpp>
#include <northstarcpp/core/world_space.hpp>
#include <northstarcpp/core/world_origin.hpp>
#include <array>
#include <cstddef>
#include <optional>
#include <type_traits>

namespace northstarcpp::world::math_bridge {
static_assert(sizeof(Vec3d)==3*sizeof(core::f64) &&
              alignof(Vec3d)==alignof(core::f64),
              "World Vec3d storage ABI");
static_assert(sizeof(Vec3f)==3*sizeof(core::f32) &&
              alignof(Vec3f)==alignof(core::f32),
              "World Vec3f storage ABI");
static_assert(std::is_standard_layout_v<Vec3d> &&
              std::is_trivially_copyable_v<Vec3d>);
static_assert(std::is_standard_layout_v<Vec3f> &&
              std::is_trivially_copyable_v<Vec3f>);

inline math::WorldPosition to_canonical(Vec3d dto) noexcept {
    return {dto.x,dto.y,dto.z};
}
inline Vec3d to_world_dto(math::WorldPosition position) noexcept {
    return {position.x,position.y,position.z};
}
inline std::optional<Vec3f> to_local(Vec3d absolute,
                                      math::WorldOriginSnapshot snapshot) noexcept {
    const auto local=math::local_components_from_world(
        to_canonical(absolute),snapshot.position);
    if(!local)return std::nullopt;
    return Vec3f{(*local)[0],(*local)[1],(*local)[2]};
}
inline std::optional<Vec3d> to_absolute(Vec3f local,
                                        math::WorldOriginSnapshot snapshot) noexcept {
    const auto absolute=math::world_from_local_components(
        {local.x,local.y,local.z},snapshot.position);
    if(!absolute)return std::nullopt;
    return to_world_dto(*absolute);
}
} // namespace northstarcpp::world::math_bridge
