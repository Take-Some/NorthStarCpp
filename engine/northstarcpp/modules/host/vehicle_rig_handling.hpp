#pragma once
// NorthStarCpp .nvehicle v4 handling adapter. Converts high-level vehicle
// tuning to the existing provider-neutral wheel/rig ABI. SI units throughout.
#include "vehicle_rig_xml.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace northstarcpp {
inline void apply_vehicle_handling(VehicleRigAsset& asset) {
    if(!asset.handling)return;
    auto const& h=*asset.handling;
    auto valid=[](float n,float lo,float hi) {
        return std::isfinite(n)&&n>=lo&&n<=hi;
    };
    if(!valid(h.front_drive_bias,0.f,1.f) ||
       !valid(h.front_brake_bias,0.f,1.f) ||
       !valid(h.steering_factor,0.05f,1.f) ||
       !valid(h.longitudinal_grip,0.1f,4.f) ||
       !valid(h.lateral_grip,0.1f,4.f) ||
       !valid(h.spring_factor,0.1f,4.f) ||
       !valid(h.damper_factor,0.1f,4.f) ||
       !valid(h.air_drag_factor,0.1f,4.f) ||
       !valid(h.rolling_factor,0.1f,4.f))
        throw std::invalid_argument("Invalid .nvehicle v4 handling profile");

    // Use the authored axle positions, not wheel order, to distribute drive
    // and braking to the front/rear axles. Multiple wheels per axle work.
    if(asset.wheels.size()<2)
        throw std::invalid_argument("Handling profile needs a multi-wheel rig");
    auto bounds=std::minmax_element(asset.wheels.begin(),asset.wheels.end(),
        [](auto const& a,auto const& b){return a.mount[2]<b.mount[2];});
    float const front_z=bounds.second->mount[2];
    float const rear_z=bounds.first->mount[2];
    if(!std::isfinite(front_z)||!std::isfinite(rear_z)||
       front_z-rear_z<.1f)
        throw std::invalid_argument("Handling profile needs distinct axle positions");
    float const split=rear_z+.5f*(front_z-rear_z);
    unsigned front_count=0,rear_count=0;
    for(auto const& wheel:asset.wheels)
        (wheel.mount[2]>split?front_count:rear_count)++;
    if(!front_count||!rear_count)
        throw std::invalid_argument("Cannot divide vehicle wheels into axles");

    // Both axle groups have a normalized total drive/brake share. A 0.0
    // bias means rear-only; 1.0 means front-only; 0.5 means equal axles.
    // Bias is converted to per-wheel coefficients in [0..1].
    for(auto& wheel:asset.wheels) {
        bool const front=wheel.mount[2]>split;
        wheel.drive_factor=front?
            h.front_drive_bias/static_cast<float>(front_count):
            (1.f-h.front_drive_bias)/static_cast<float>(rear_count);
        wheel.brake_factor=front?
            h.front_brake_bias/static_cast<float>(front_count):
            (1.f-h.front_brake_bias)/static_cast<float>(rear_count);
        wheel.steer_factor*=h.steering_factor;
        wheel.grip_long*=h.longitudinal_grip;
        wheel.grip_lat*=h.lateral_grip;
        wheel.spring_rate*=h.spring_factor;
        wheel.damper_rate*=h.damper_factor;
        if(!valid(wheel.grip_long,.05f,4.f)||
           !valid(wheel.grip_lat,.05f,4.f)||
           !valid(wheel.spring_rate,500.f,5.e9f)||
           !valid(wheel.damper_rate,0.f,1.e9f))
            throw std::invalid_argument("Handling profile exceeds wheel ABI limits");
    }
    asset.setup.aerodynamic_drag*=h.air_drag_factor;
    asset.setup.rolling_resistance*=h.rolling_factor;
    if(!valid(asset.setup.aerodynamic_drag,0.f,500.f)||
       !valid(asset.setup.rolling_resistance,0.f,.5f))
        throw std::invalid_argument("Handling profile exceeds rig ABI limits");
}
} // namespace northstarcpp
