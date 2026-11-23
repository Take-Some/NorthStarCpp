#pragma once
// NorthStar *.nptfx XML emitter graph for GPU particle runtime.
// AssetStore/VFS owns file loading; this file only validates and cooks data.
#include "gpu_particles.hpp"
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace northstarcpp::render::particles {
struct ParticleEffect {
    std::string id;
    std::vector<GpuEmitter> emitters;
};
inline ParticleEffect parse_effect(std::string_view xml) {
    if(xml.empty()||xml.size()>128u*1024u ||
       xml.find("<!")!=std::string_view::npos)
        throw std::invalid_argument("Unsafe or oversized particle XML");
    boost::property_tree::ptree doc;
    std::istringstream input{std::string(xml)};
    boost::property_tree::read_xml(input,doc,
        boost::property_tree::xml_parser::trim_whitespace);
    if(doc.size()!=1||!doc.get_child_optional("particleEffect"))
        throw std::invalid_argument("Particle XML needs <particleEffect>");
    const auto& root=doc.get_child("particleEffect");
    if(root.get<int>("<xmlattr>.version")!=1)
        throw std::invalid_argument("Unsupported particle effect version");
    ParticleEffect result;
    result.id=root.get<std::string>("<xmlattr>.id");
    if(result.id.empty()||result.id.size()>96 ||
       !std::all_of(result.id.begin(),result.id.end(),[](unsigned char c){
           return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||
               (c>='0'&&c<='9')||c=='_'||c=='-';
       }))throw std::invalid_argument("Unsafe effect identifier");
    for(const auto& [name,node]:root) {
        if(name=="<xmlattr>")continue;
        if(name!="emitter")throw std::invalid_argument("Unknown effect node");
        if(result.emitters.size()>=max_emitters)
            throw std::invalid_argument("Particle graph emitter budget exceeded");
        const auto& a=node.get_child("<xmlattr>");
        GpuEmitter e{};
        e.position_rate={
            a.get<float>("x",0.f),a.get<float>("y",0.f),
            a.get<float>("z",0.f),a.get<float>("rate")
        };
        e.velocity_spread={
            a.get<float>("vx",0.f),a.get<float>("vy",0.f),
            a.get<float>("vz",0.f),a.get<float>("spread",0.f)
        };
        e.lifetime_size={
            a.get<float>("minLife",.1f),a.get<float>("maxLife",1.f),
            a.get<float>("size",.05f),a.get<float>("turbulence",0.f)
        };
        e.metadata={
            a.get<std::uint32_t>("kind"),a.get<std::uint32_t>("seed",1u),
            a.get<std::uint32_t>("id"),0u
        };
        if(!valid(e))throw std::invalid_argument("Invalid particle emitter");
        for(const auto& old:result.emitters)if(old.metadata[2]==e.metadata[2])
            throw std::invalid_argument("Duplicate emitter ID in XML");
        result.emitters.push_back(e);
    }
    if(result.emitters.empty())
        throw std::invalid_argument("Particle graph needs an emitter");
    return result;
}
} // namespace northstarcpp::render::particles
