#pragma once
// Provider-neutral Endorphin auto-ragdoll policy.
// Pre-solve estimated impulses are not final solver impulses. Deliberately
// conservative thresholds avoid triggering a ragdoll on ordinary footsteps.
#include <northstarcpp/physics_contact_impacts_plugin.h>
#include <cmath>
#include <cstdint>

namespace northstarcpp::endorphin {
inline bool severe_player_impact(
    NorthStarPhysicsImpactEvent const& impact,
    std::uint32_t controlled_index) noexcept {
    const bool involving_player=
        impact.first_index==controlled_index ||
        impact.second_index==controlled_index;
    return involving_player &&
           std::isfinite(impact.estimated_energy_j) &&
           std::isfinite(impact.estimated_normal_impulse_ns) &&
           std::isfinite(impact.normal_approach_speed_mps) &&
           impact.estimated_energy_j>=240.f &&
           impact.estimated_normal_impulse_ns>=18.f &&
           impact.normal_approach_speed_mps>=5.5f;
}
} // namespace northstarcpp::endorphin
