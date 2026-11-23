// NorthStarCpp — canonical vehicle-only kinematic helpers.
// Both traffic planning and native dynamics depend on this domain module.
#pragma once
#include <algorithm>
#include <cmath>

namespace northstarcpp::vehicle::kinematics {
// Maximum speed from v^2 <= 2*a*d, with a prevalidated positive deceleration.
// Caller owns brake-model policy and clamps its acceleration independently.
inline float speed_for_stopping_distance(float deceleration,float clear_distance) noexcept {
    return std::sqrt(2.f*deceleration*std::max(0.f,clear_distance));
}
} // namespace northstarcpp::vehicle::kinematics
