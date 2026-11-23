#pragma once
#include <northstarcpp/vehicle_cabin_plugin.h>
#include <northstarcpp/vehicle_powertrain_plugin.h>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <optional>
namespace northstarcpp {
// Authorable SI-based parameters; no external engine ABI dependencies.
struct VehicleHandlingProfile {
    float front_drive_bias=0.5f;
    float front_brake_bias=0.5f;
    float steering_factor=1.f;
    float longitudinal_grip=1.f;
    float lateral_grip=1.f;
    float spring_factor=1.f;
    float damper_factor=1.f;
    float air_drag_factor=1.f;
    float rolling_factor=1.f;
};
struct VehicleIdentity {
    std::string model;
    std::string manufacturer;
    std::string vehicle_class;
};
struct VehicleTrafficProfile {
    float cruise_speed_mps=12.f;
    float minimum_gap_m=3.f;
    float headway_seconds=1.5f;
    float comfortable_brake_mps2=3.f;
    bool obey_signals=true;
    bool allow_overtake=false;
};
struct VehicleRigAsset {
    NorthStarVehicleRig setup{};
    std::vector<NorthStarVehicleWheelConfig> wheels;
    std::vector<std::string> wheel_visual_nodes; // optional authored scene names
    std::vector<NorthStarVehicleSeatConfig> seats;
    std::vector<NorthStarVehicleDoorConfig> doors;
    std::vector<std::string> door_visual_nodes;
    std::optional<NorthStarVehiclePowertrainConfig> powertrain;
    std::optional<VehicleHandlingProfile> handling;
    std::optional<VehicleIdentity> identity;
    // Public VFS models used by the Content Browser and optional scene visuals.
    std::string visual_mesh;
    std::string wheel_mesh;
    std::optional<VehicleTrafficProfile> traffic;
    std::string contact_mode="flat";
    float surface_friction=1.f;
    NorthStarVehicleRig view() const {
        auto result=setup;
        result.wheel_count=static_cast<std::uint32_t>(wheels.size());
        result.wheels=wheels.data();
        result.seat_count=static_cast<std::uint32_t>(seats.size());
        result.seats=seats.data();
        return result;
    }
};
VehicleRigAsset parse_vehicle_rig_xml(std::string_view text);
}
