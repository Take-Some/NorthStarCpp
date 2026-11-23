#pragma once
// Provider-neutral vehicle condition model. SI impact energy, no physics owner.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
namespace northstarcpp::vehicle_damage {
struct State {
    float body=1.f;
    float engine=1.f;
    float steering=1.f;
    float running_gear=1.f;
    float last_delta_v_mps=0.f;
    std::uint64_t impact_count=0;
    bool immobilized=false;
};
inline void apply_impact(State& s,float energy_joules,float mass_kg) {
    if(!std::isfinite(energy_joules)||!std::isfinite(mass_kg)||
       energy_joules<0.f||energy_joules>1.e11f||
       mass_kg<100.f||mass_kg>1.e9f)
        throw std::invalid_argument("Invalid vehicle impact energy or mass");
    float const delta_v=std::sqrt(2.f*energy_joules/mass_kg);
    // The first 1 m/s equivalent impulse is a parking/contact tolerance.
    // Damage is sublinear and saturates rather than becoming negative.
    float const severity=std::clamp((delta_v-1.f)/24.f,0.f,1.f);
    s.last_delta_v_mps=delta_v;
    ++s.impact_count;
    s.body=std::clamp(s.body-severity*.75f,0.f,1.f);
    s.engine=std::clamp(s.engine-severity*.45f,0.f,1.f);
    s.steering=std::clamp(s.steering-severity*.28f,0.f,1.f);
    s.running_gear=std::clamp(s.running_gear-severity*.38f,0.f,1.f);
    s.immobilized=s.engine<=.08f || s.running_gear<=.08f;
}
inline float throttle_scale(State const& s) noexcept {
    if(s.immobilized)return 0.f;
    return std::clamp(s.engine,0.f,1.f)*std::clamp(s.running_gear,0.f,1.f);
}
inline float steering_scale(State const& s) noexcept {
    return std::clamp(s.steering,0.f,1.f);
}
inline void repair(State& s) noexcept {s=State{};}
} // namespace northstarcpp::vehicle_damage
