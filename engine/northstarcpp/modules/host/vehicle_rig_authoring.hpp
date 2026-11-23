// NorthStarCpp typed .nvehicle XML authoring (in-memory, no disk side effects).
// Safe for transactions: caller retains original string for Undo and must
// commit atomically only after verifying the resource revision on disk.
#pragma once
#include "vehicle_rig_xml.hpp"
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <array>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace northstarcpp::vehicle_authoring {
enum class Section { rig, wheel, handling, traffic };
struct ScalarEdit {
    Section section=Section::rig;
    std::size_t wheel_index=0;
    std::string field;
    float value=0.f;
};
inline std::string patch_xml(std::string_view xml,ScalarEdit const& edit) {
    if(xml.empty() || xml.size()>131072)
        throw std::invalid_argument("Invalid .nvehicle XML length");
    if(!std::isfinite(edit.value) || std::abs(edit.value)>1.e9f)
        throw std::invalid_argument("Vehicle scalar is nonfinite or too large");
    auto permitted=[&](std::initializer_list<std::string_view> names) {
        for(auto const name:names)
            if(edit.field==name)return true;
        return false;
    };
    bool allowed=false;
    switch(edit.section) {
        case Section::rig:allowed=permitted({
            "mass","yaw_inertia","center_of_mass_y","engine_force",
            "brake_force","aerodynamic_drag","rolling_resistance",
            "surface_friction"});break;
        case Section::wheel:allowed=permitted({
            "x","y","z","radius","rest_length","travel",
            "spring_rate","damper_rate","grip_long","grip_lat",
            "steer","drive","brake","inertia"});break;
        case Section::handling:allowed=permitted({
            "front_drive_bias","front_brake_bias","steering_factor",
            "longitudinal_grip","lateral_grip","spring_factor",
            "damper_factor","air_drag_factor","rolling_factor"});break;
        case Section::traffic:allowed=permitted({
            "cruise_speed_mps","minimum_gap_m","headway_seconds",
            "comfortable_brake_mps2"});break;
    }
    if(!allowed)throw std::invalid_argument("Vehicle scalar property not authorable");
    if(edit.section==Section::wheel &&
       ((edit.field=="radius" && (edit.value<=.01f || edit.value>100.f)) ||
        (edit.field=="spring_rate" && edit.value<=0.f) ||
        (edit.field=="damper_rate" && edit.value<0.f) ||
        (edit.field=="rest_length" && edit.value<0.f) ||
        (edit.field=="travel" && edit.value<0.f)))
        throw std::invalid_argument("Physically invalid wheel or suspension setting");
    if(edit.section==Section::rig && edit.field=="mass" && edit.value<=0.f)
        throw std::invalid_argument("Vehicle mass must be positive");
    auto const before=parse_vehicle_rig_xml(xml); // validate input
    std::istringstream input(std::string{xml});
    input.imbue(std::locale::classic());
    boost::property_tree::ptree tree;
    boost::property_tree::read_xml(input,tree,
        boost::property_tree::xml_parser::no_comments);
    auto& parent=tree.get_child("NorthStarVehicleRig");
    boost::property_tree::ptree* node=nullptr;
    if(edit.section==Section::rig)node=&parent;
    else if(edit.section==Section::wheel) {
        std::size_t index=0;
        for(auto& child:parent)
            if(child.first=="Wheel" && index++==edit.wheel_index) {
                node=&child.second;break;
            }
    }else {
        auto key=edit.section==Section::handling?"Handling":"Traffic";
        for(auto& child:parent)
            if(child.first==key) {node=&child.second;break;}
    }
    if(!node)throw std::out_of_range("Vehicle authoring section not present");
    auto const attr="<xmlattr>."+edit.field;
    if(!node->get_optional<std::string>(attr))
        throw std::invalid_argument("Vehicle attribute is not present");
    std::ostringstream value;
    value.imbue(std::locale::classic());
    value<<std::setprecision(9)<<edit.value;
    node->put(attr,value.str());
    std::ostringstream output;
    output.imbue(std::locale::classic());
    boost::property_tree::write_xml(output,tree,
        boost::property_tree::xml_writer_make_settings<std::string>(' ',2));
    auto result=output.str();
    if(result.size()>131072)
        throw std::length_error("Edited .nvehicle exceeds 128 KiB");
    auto const after=parse_vehicle_rig_xml(result); // validator is authoritative
    if(after.wheels.size()!=before.wheels.size() ||
       after.seats.size()!=before.seats.size() ||
       after.doors.size()!=before.doors.size())
        throw std::runtime_error("Vehicle patch altered rig topology");
    return result;
}
} // namespace northstarcpp::vehicle_authoring
