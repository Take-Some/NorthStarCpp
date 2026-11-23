#pragma once
// Conservative lane-change gating, independent of world provider/renderer.
// All distances are measured along candidate lane in metres.
#include "vehicle_rig_xml.hpp"
#include <algorithm>
#include <cmath>
namespace northstarcpp::vehicle_traffic {
struct LaneObservation {
    float front_gap_m=0.f;
    float rear_gap_m=0.f;
    float rear_closing_speed_mps=0.f;
    float vehicle_speed_mps=0.f;
    bool lateral_clear=false;
    bool sensed=false;
};
inline bool safe_lane_change(LaneObservation const& obs,
                             VehicleTrafficProfile const& driver) noexcept {
    if(!obs.sensed||!obs.lateral_clear)return false;
    for(float x:{obs.front_gap_m,obs.rear_gap_m,
                 obs.rear_closing_speed_mps,obs.vehicle_speed_mps,
                 driver.minimum_gap_m,driver.headway_seconds})
        if(!std::isfinite(x)||x<0.f)return false;
    auto const headway=std::clamp(driver.headway_seconds,1.f,4.f);
    auto const min_gap=std::max(3.f,driver.minimum_gap_m);
    // Check forward headway and worst-case approach of the follower.
    float const need_front=min_gap+
        obs.vehicle_speed_mps*headway;
    float const need_rear=min_gap+
        obs.rear_closing_speed_mps*headway;
    return obs.front_gap_m>=need_front &&
           obs.rear_gap_m>=need_rear;
}
} // namespace northstarcpp::vehicle_traffic
