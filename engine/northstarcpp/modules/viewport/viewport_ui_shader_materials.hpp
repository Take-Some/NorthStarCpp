#pragma once
// Strict provider-neutral parser for V8-authored GPU UI material regions.
// CEF supplies geometry; engine.ui document owns actual uniforms.
#include <northstarcpp/render_ui_api.h>
#include <boost/property_tree/json_parser.hpp>
#include <array>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace northstarcpp::ui_shader_materials {
inline std::vector<float> array(const boost::property_tree::ptree& node,
                                std::size_t count) {
    std::vector<float> values;
    for(const auto& [key,value]:node) {
        if(!key.empty() || values.size()>=count)
            throw std::invalid_argument("Invalid UI shader material array");
        const float n=value.get_value<float>();
        if(!std::isfinite(n)||n<0.f||n>1.f)
            throw std::invalid_argument("UI shader uniform outside [0,1]");
        values.push_back(n);
    }
    if(values.size()!=count)
        throw std::invalid_argument("UI material array element count mismatch");
    return values;
}
inline std::vector<NorthStarRenderUiMaterial> parse(const std::string& data) {
    if(data.empty())return {};
    if(data.size()>2048)
        throw std::invalid_argument("GPU UI material JSON exceeds 2048 bytes");
    boost::property_tree::ptree root;
    std::istringstream input(data);
    boost::property_tree::read_json(input,root);
    if(root.get<unsigned>("version")!=1)
        throw std::invalid_argument("Unsupported UI GPU material version");
    const auto& nodes=root.get_child("regions");
    if(nodes.size()>NORTHSTARCPP_RENDER_UI_MAX_MATERIALS)
        throw std::invalid_argument("Too many GPU UI material regions");
    std::vector<NorthStarRenderUiMaterial> result;
    for(const auto& entry:nodes) {
        if(!entry.first.empty())
            throw std::invalid_argument("UI regions must be JSON array");
        auto const& node=entry.second;
        auto const rect=array(node.get_child("rect"),4);
        auto const tint=array(node.get_child("tint"),4);
        const auto effect=node.get<unsigned>("effect");
        const auto strength=node.get<float>("strength");
        const auto radius=node.get<float>("radius");
        if(effect>3||!std::isfinite(strength)||!std::isfinite(radius)||
           strength<0.f||strength>1.f||radius<0.f||radius>1.f||
           rect[2]<=0.f||rect[3]<=0.f||
           rect[0]+rect[2]>1.002f||rect[1]+rect[3]>1.002f)
            throw std::invalid_argument("Invalid UI material effect or rect");
        NorthStarRenderUiMaterial material{};
        material.x=rect[0];material.y=rect[1];
        material.width=std::min(rect[2],1.f-rect[0]);
        material.height=std::min(rect[3],1.f-rect[1]);
        if(material.width<=0.f||material.height<=0.f)
            throw std::invalid_argument("Out of viewport UI material");
        material.effect=float(effect);
        material.strength=strength;material.radius=radius;
        material.r=tint[0];material.g=tint[1];material.b=tint[2];
        material.a=tint[3];
        result.push_back(material);
    }
    return result;
}
} // namespace northstarcpp::ui_shader_materials
