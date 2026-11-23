// NorthStarCpp — bounded XML timecycle asset, independent of render backend.
#pragma once
#include "sky_environment_volumes.hpp"
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace northstarcpp::timecycle_profile {
struct Profile {
    std::vector<SkyTimeCycleKey> keys;
    std::vector<SkyEnvironmentVolume> volumes;
};
inline SkyTimeCycleValues values(boost::property_tree::ptree const& item) {
    auto const& a=item.get_child("<xmlattr>");
    SkyTimeCycleValues v;
    v.sun_intensity=a.get<double>("sunIntensity");
    v.moon_intensity=a.get<double>("moonIntensity");
    v.cloud_coverage=a.get<double>("cloudCoverage");
    v.fog_density=a.get<double>("fogDensity");
    v.haze=a.get<double>("haze");
    v.star_density=a.get<double>("starDensity");
    SkyTimeCycle::validate(v);
    return v;
}
inline Profile parse(std::string_view xml) {
    if(xml.size()>256u*1024u || xml.find("<!")!=xml.npos)
        throw std::invalid_argument("Invalid or oversized timecycle XML");
    boost::property_tree::ptree root;
    std::istringstream input(std::string{xml});
    boost::property_tree::read_xml(input,root,
        boost::property_tree::xml_parser::trim_whitespace);
    if(root.size()!=1 || !root.get_child_optional("timecycle"))
        throw std::invalid_argument("Timecycle XML requires a single <timecycle> root");
    auto const& document=root.get_child("timecycle");
    if(document.get<int>("<xmlattr>.version")!=1)
        throw std::invalid_argument("Unsupported timecycle XML version");
    Profile profile;
    for(auto const& [name,item]:document) {
        if(name=="<xmlattr>")continue;
        if(name=="key") {
            if(profile.keys.size()>=64)
                throw std::invalid_argument("Too many timecycle keys");
            SkyTimeCycleKey key;
            key.hour=item.get<double>("<xmlattr>.hour");
            key.values=values(item);
            profile.keys.push_back(key);
        } else if(name=="volume") {
            if(profile.volumes.size()>=256)
                throw std::invalid_argument("Too many environment volumes");
            auto const& a=item.get_child("<xmlattr>");
            SkyEnvironmentVolume v;
            v.id=a.get<std::string>("id");
            auto const kind=a.get<std::string>("kind");
            if(kind=="weather")v.kind=SkyVolumeKind::Weather;
            else if(kind=="interior")v.kind=SkyVolumeKind::Interior;
            else if(kind=="underwater")v.kind=SkyVolumeKind::Underwater;
            else if(kind=="fog")v.kind=SkyVolumeKind::Fog;
            else throw std::invalid_argument("Unknown environment volume kind");
            auto const shape=a.get<std::string>("shape","box");
            if(shape=="box")v.shape=SkyVolumeShape::Box;
            else if(shape=="sphere")v.shape=SkyVolumeShape::Sphere;
            else throw std::invalid_argument("Unknown environment volume shape");
            v.center={a.get<double>("x"),a.get<double>("y"),a.get<double>("z")};
            v.half_extents={a.get<double>("hx",5.),a.get<double>("hy",5.),
                            a.get<double>("hz",5.)};
            v.radius=a.get<double>("radius",5.);
            v.fade_distance=a.get<double>("fade",2.);
            v.strength=a.get<double>("strength",1.);
            v.priority=a.get<int>("priority",0);
            v.enabled=a.get<bool>("enabled",true);
            auto const precipitation=a.get<std::string>("precipitation","none");
            if(precipitation=="none")v.precipitation=SkyPrecipitation::None;
            else if(precipitation=="rain")v.precipitation=SkyPrecipitation::Rain;
            else if(precipitation=="snow")v.precipitation=SkyPrecipitation::Snow;
            else throw std::invalid_argument("Unknown precipitation type");
            v.precipitation_intensity=a.get<double>("precipitationIntensity",0.);
            if(v.kind==SkyVolumeKind::Fog) {
                // A local fog volume only affects extinction, never the sun,
                // sky colours, precipitation or global TimeCycle.
                v.values={};
                v.values.fog_density=a.get<double>("fogDensity");
            } else v.values=values(item);
            SkyEnvironmentVolumes::validate(v);
            profile.volumes.push_back(std::move(v));
        } else if(!name.empty())
            throw std::invalid_argument("Unknown timecycle XML element: "+name);
    }
    if(profile.keys.empty()&&profile.volumes.empty())
        throw std::invalid_argument("Empty timecycle profile");
    if(!profile.keys.empty()) {
        SkyTimeCycle check;
        check.configure(profile.keys);
    }
    if(!profile.volumes.empty()) {
        SkyEnvironmentVolumes check;
        check.configure(profile.volumes);
    }
    return profile;
}
} // namespace northstarcpp::timecycle_profile
