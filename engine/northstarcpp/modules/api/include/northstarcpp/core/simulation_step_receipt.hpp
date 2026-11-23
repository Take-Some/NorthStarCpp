// Authoritative completed native physics steps. Not a scheduler/clock double.
// The physics provider owns integration; readers consume immutable receipts.
#pragma once
#include <cstdint>
#include <cmath>
#include <optional>
namespace northstarcpp::core {
struct SimulationStepReceipt {
    std::uint64_t first_tick=0; // exclusive start
    std::uint64_t last_tick=0;  // inclusive end when steps>0
    std::uint64_t steps=0;
    double integrated_seconds=0.;
    explicit operator bool() const noexcept {return steps!=0;}
};
inline std::optional<SimulationStepReceipt> make_simulation_step_receipt(
    std::uint64_t before,std::uint64_t after,double fixed_step) noexcept {
    if(after<before || !std::isfinite(fixed_step) ||
       fixed_step<=0. || fixed_step>1.)return std::nullopt;
    const auto count=after-before;
    const auto seconds=double(count)*fixed_step;
    if(!std::isfinite(seconds)||seconds>1.)return std::nullopt;
    return SimulationStepReceipt{before,after,count,seconds};
}
} // namespace northstarcpp::core
