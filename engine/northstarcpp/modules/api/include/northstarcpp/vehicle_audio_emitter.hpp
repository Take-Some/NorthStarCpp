// A vehicle may own audio only if native powertrain reports running RPM.
// No sound from scene-name guesses, waypoint AI intentions or visual speed.
#pragma once
#include <northstarcpp/audio_emitter_component.hpp>
#include <northstarcpp/vehicle_plugin.h>
#include <northstarcpp/vehicle_powertrain_plugin.h>
#include <algorithm>
#include <cmath>
#include <optional>
namespace northstarcpp::acoustics {
inline std::optional<AudioEmitterComponent> powertrain_audio_emitter(
    EntityId authored_entity,NorthStarVehicleState const& vehicle,
    NorthStarVehiclePowertrainState const& powertrain) {
    if(!authored_entity ||
       vehicle.size<sizeof(NorthStarVehicleState) ||
       powertrain.size<sizeof(NorthStarVehiclePowertrainState) ||
       !std::isfinite(powertrain.engine_rpm) ||
       powertrain.engine_rpm<250.f ||
       powertrain.engine_rpm>25000.f ||
       !std::isfinite(powertrain.delivered_torque_nm) ||
       !std::isfinite(vehicle.position[0])||
       !std::isfinite(vehicle.position[1])||
       !std::isfinite(vehicle.position[2]))
        return std::nullopt;
    AudioEmitterComponent c{};
    c.entity=authored_entity;
    c.cause=AudioCause::VehiclePowertrain;
    c.evidence=Evidence::RunningPowertrain;
    c.source_resident=true;c.looping=true;
    c.world_position={vehicle.position[0],vehicle.position[1],
                      vehicle.position[2]};
    // Real tachometer state, not car linear speed, determines excitation.
    c.excitation=std::clamp(powertrain.engine_rpm/7000.f,.025f,1.f);
    c.radius_metres=80.f;
    return c;
}
} // namespace northstarcpp::acoustics
