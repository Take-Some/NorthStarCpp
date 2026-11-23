// NorthStarCpp — typed world origin boundary, not a second vector/matrix library.
// World positions use f64; relative frame/physics offsets use the canonical math::float3.
#pragma once
#include <cmath>
#include <limits>
#include <optional>
#include <array>
#include <northstarcpp/core/math.hpp>

namespace northstarcpp::math {
struct WorldPosition final {
    core::f64 x = 0.0;
    core::f64 y = 0.0;
    core::f64 z = 0.0;
};

inline bool finite(WorldPosition p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

inline std::optional<std::array<core::f32,3>> local_components_from_world(WorldPosition p, WorldPosition origin) noexcept {
    if (!finite(p) || !finite(origin)) return std::nullopt;
    const core::f64 x = p.x - origin.x;
    const core::f64 y = p.y - origin.y;
    const core::f64 z = p.z - origin.z;
    constexpr core::f64 max_float = static_cast<core::f64>(std::numeric_limits<core::f32>::max());
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
        std::abs(x) > max_float || std::abs(y) > max_float || std::abs(z) > max_float)
        return std::nullopt;
    return std::array<core::f32,3>{static_cast<core::f32>(x),static_cast<core::f32>(y),static_cast<core::f32>(z)};
}

inline std::optional<float3> local_from_world(WorldPosition p, WorldPosition origin) {
    auto components=local_components_from_world(p,origin);
    if(!components)return std::nullopt;
    return float3((*components)[0],(*components)[1],(*components)[2]);
}

inline std::optional<WorldPosition> world_from_local_components(
    std::array<core::f32,3> const& local,WorldPosition origin) noexcept {
    if (!finite(origin) || !std::isfinite(local[0]) ||
        !std::isfinite(local[1]) || !std::isfinite(local[2]))
        return std::nullopt;
    const WorldPosition p{origin.x+local[0],origin.y+local[1],
                          origin.z+local[2]};
    return finite(p) ? std::optional<WorldPosition>(p) : std::nullopt;
}
inline std::optional<WorldPosition> world_from_local(float3 const& local,
                                                      WorldPosition origin) noexcept {
    return world_from_local_components({local.x,local.y,local.z},origin);
}
} // namespace northstarcpp::math
