// NorthStarCpp
// Copyright (c) 2026 Kayla's Systems - Kayla Verner.
#pragma once

#include <northstarcpp/scene_world.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace northstarcpp::scene_spatial_detail {

inline bool finite(Vector3 const& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline float squared(float v) { return v * v; }

inline float box_distance_sq(Vector3 point, Vector3 a, Vector3 b)
{
    auto axis = [](float p, float lo, float hi) {
        if (p < lo) return lo-p;
        if (p > hi) return p-hi;
        return 0.f;
    };
    return squared(axis(point.x,a.x,b.x)) +
        squared(axis(point.y,a.y,b.y)) + squared(axis(point.z,a.z,b.z));
}

inline int grid_coord(float world, float grid)
{
    auto const result = std::floor(static_cast<double>(world) / grid);
    if (!std::isfinite(result) || result < static_cast<double>(INT32_MIN) ||
        result > static_cast<double>(INT32_MAX))
        throw std::out_of_range("Invalid scene spatial index coordinate");
    return static_cast<int>(result);
}

inline Vector3 add(Vector3 a, Vector3 b)
{
    return {a.x+b.x,a.y+b.y,a.z+b.z};
}

inline float extent(SceneObject const& object)
{
    return object.size * 0.5f * std::max({object.node.scale.x,
        object.node.scale.y,object.node.scale.z});
}

} // namespace northstarcpp::scene_spatial_detail
