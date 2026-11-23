// NorthStarCpp — one grid-based floating-origin proposal policy.
// WorldOrigin is the *only* authority for committed origin revisions.
// All policies are pure calculations; no provider or scene state is mutated.
#pragma once
#include <northstarcpp/core/world_origin.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace northstarcpp::math {
struct GridOriginPolicy final {
    double threshold_metres=512.0;
    double grid_metres=64.0;
    void validate() const {
        if(!std::isfinite(threshold_metres) || !std::isfinite(grid_metres) ||
           grid_metres<1. || threshold_metres<2.*grid_metres ||
           threshold_metres>1.e7)
            throw std::invalid_argument("Invalid World Origin grid policy");
    }
};
// Absolute X/Z positions are snapped to a grid. The Y origin remains zero
// to avoid unexpected vertical discontinuities in ground and gravity.
// The scene coordinator is responsible for rebase transaction/epoch.
inline std::optional<WorldPosition> propose_world_origin(
    WorldOriginSnapshot const& current,WorldPosition absolute_focus,
    GridOriginPolicy const& policy={}) {
    policy.validate();
    if(!finite(current.position) || !finite(absolute_focus) ||
       std::abs(absolute_focus.x)>1.e12 ||
       std::abs(absolute_focus.z)>1.e12)
        throw std::invalid_argument("Invalid World Origin focus");
    const auto dx=absolute_focus.x-current.position.x;
    const auto dz=absolute_focus.z-current.position.z;
    if(!std::isfinite(dx) || !std::isfinite(dz))
        throw std::invalid_argument("Invalid World Origin delta");
    if(std::max(std::abs(dx),std::abs(dz))<policy.threshold_metres)
        return std::nullopt;
    const WorldPosition proposed{
        std::floor(absolute_focus.x/policy.grid_metres)*policy.grid_metres,
        0.,
        std::floor(absolute_focus.z/policy.grid_metres)*policy.grid_metres
    };
    if(!finite(proposed))
        throw std::invalid_argument("Invalid snapped World Origin");
    return proposed;
}
} // namespace northstarcpp::math
