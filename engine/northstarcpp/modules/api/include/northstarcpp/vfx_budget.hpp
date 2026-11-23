#pragma once
// NorthStarCpp provider-neutral visual-effects admission and telemetry.
// Budgeting is cosmetic only: it must never delete gameplay or physics state.
#include <cstddef>
#include <cstdint>

namespace northstarcpp {

// Runtime and editor previews share the same bounded effect-policy contract.
// A backend is free to render fewer sprites, but not to allocate an unbounded
// amount of transient visual geometry.
struct VfxBudget {
    std::uint32_t max_emitters=32;
    std::uint32_t max_visuals_per_frame=896;
};
inline constexpr bool valid_vfx_budget(VfxBudget b) noexcept {
    return b.max_emitters>=1 && b.max_emitters<=32 &&
           b.max_visuals_per_frame>=2 && b.max_visuals_per_frame<=896;
}
struct VfxTelemetry {
    std::uint64_t evicted_emitters=0;
    std::uint64_t suppressed_visuals=0;
    std::uint32_t active_emitters=0;
    std::uint32_t active_visuals=0;
    std::uint32_t peak_visuals=0;
    std::uint32_t suppressed_this_frame=0;
};
} // namespace northstarcpp
