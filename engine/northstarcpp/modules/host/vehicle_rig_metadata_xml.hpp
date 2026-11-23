#pragma once
// NorthStarCpp .nvehicle v4 authoring model, independent of external engines.
#include "vehicle_rig_xml.hpp"
#include <boost/property_tree/ptree.hpp>
#include <cmath>
#include <stdexcept>
#include <string>
namespace northstarcpp::vehicle_metadata_xml {
using boost::property_tree::ptree;
inline float number(ptree const& node,char const* name) {
    auto const value=node.get<float>(std::string("<xmlattr>.")+name);
    if(!std::isfinite(value))
        throw std::invalid_argument(std::string("Non-finite vehicle option: ")+name);
    return value;
}
inline bool bit(ptree const& node,char const* name) {
    auto const value=node.get<unsigned>(std::string("<xmlattr>.")+name);
    if(value>1)throw std::invalid_argument(
        std::string("Vehicle flag must be 0/1: ")+name);
    return value!=0;
}
inline std::string name(ptree const& node,char const* key) {
    auto const value=node.get<std::string>(std::string("<xmlattr>.")+key);
    if(value.empty()||value.size()>80)
        throw std::invalid_argument(std::string("Invalid vehicle identity: ")+key);
    for(unsigned char c:value)
        if(c<32 || c==127)
            throw std::invalid_argument("Control character in vehicle identity");
    return value;
}
inline VehicleIdentity identity(ptree const& node) {
    VehicleIdentity result;
    result.model=name(node,"model");
    result.manufacturer=name(node,"manufacturer");
    result.vehicle_class=name(node,"class");
    auto const& c=result.vehicle_class;
    if(c!="car"&&c!="truck"&&c!="bus"&&c!="bike"&&
       c!="trailer"&&c!="boat"&&c!="aircraft"&&c!="rail"&&c!="other")
        throw std::invalid_argument("Unknown NorthStar vehicle class");
    return result;
}
inline VehicleHandlingProfile handling(ptree const& node) {
    VehicleHandlingProfile h;
    h.front_drive_bias=number(node,"front_drive_bias");
    h.front_brake_bias=number(node,"front_brake_bias");
    h.steering_factor=number(node,"steering_factor");
    h.longitudinal_grip=number(node,"longitudinal_grip");
    h.lateral_grip=number(node,"lateral_grip");
    h.spring_factor=number(node,"spring_factor");
    h.damper_factor=number(node,"damper_factor");
    h.air_drag_factor=number(node,"air_drag_factor");
    h.rolling_factor=number(node,"rolling_factor");
    return h;
}
inline VehicleTrafficProfile traffic(ptree const& node) {
    VehicleTrafficProfile t;
    t.cruise_speed_mps=number(node,"cruise_speed_mps");
    t.minimum_gap_m=number(node,"minimum_gap_m");
    t.headway_seconds=number(node,"headway_seconds");
    t.comfortable_brake_mps2=number(node,"comfortable_brake_mps2");
    t.obey_signals=bit(node,"obey_signals");
    t.allow_overtake=bit(node,"allow_overtake");
    if(t.cruise_speed_mps<0.f||t.cruise_speed_mps>90.f||
       t.minimum_gap_m<.1f||t.minimum_gap_m>100.f||
       t.headway_seconds<.2f||t.headway_seconds>10.f||
       t.comfortable_brake_mps2<.1f||t.comfortable_brake_mps2>20.f)
        throw std::invalid_argument("Invalid vehicle traffic authoring profile");
    return t;
}
} // namespace northstarcpp::vehicle_metadata_xml
