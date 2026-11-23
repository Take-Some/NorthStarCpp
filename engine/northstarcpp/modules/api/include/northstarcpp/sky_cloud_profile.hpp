#pragma once
// Authored cloud bands belong to SkyEnvironment, not to a renderer backend.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <sstream>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
namespace northstarcpp {
enum class SkyCloudBand : std::uint8_t {Low=0,Cirrus=1,Anvil=2};
struct SkyCloudLayer {
    SkyCloudBand band=SkyCloudBand::Low;
    bool enabled=false;
    double bottom_km=1.7,top_km=4.9;
    double coverage=.5,density=1.;
    double wind_x=1.,wind_z=.25; // downstream and rightward wind multipliers
    double light_scattering=1.;
};
class SkyCloudProfile final {
public:
    static constexpr std::size_t max_layers=3;
    bool configured() const noexcept{return configured_;}
    std::array<SkyCloudLayer,max_layers> const& layers() const noexcept{return layers_;}
    static void validate(SkyCloudLayer const& x) {
        auto finite=[](double v){return std::isfinite(v);};
        if(x.band>SkyCloudBand::Anvil ||
           !finite(x.bottom_km)||!finite(x.top_km)||
           x.bottom_km<.1||x.top_km<=x.bottom_km||x.top_km>30.||
           !finite(x.coverage)||x.coverage<0.||x.coverage>1.||
           !finite(x.density)||x.density<0.||x.density>4.||
           !finite(x.wind_x)||!finite(x.wind_z)||
           std::abs(x.wind_x)>5.||std::abs(x.wind_z)>5.||
           !finite(x.light_scattering)||x.light_scattering<0.||
           x.light_scattering>4.)
            throw std::invalid_argument("Invalid cloud layer");
    }
    void configure(std::vector<SkyCloudLayer> authored) {
        if(authored.empty()||authored.size()>max_layers)
            throw std::invalid_argument("Cloud profile needs 1..3 bands");
        std::array<SkyCloudLayer,max_layers> next{};
        for(std::size_t i=0;i<max_layers;++i){
            next[i].band=static_cast<SkyCloudBand>(i);next[i].enabled=false;
        }
        std::array<bool,max_layers> seen{};
        for(auto const& layer:authored){
            validate(layer);
            const auto i=static_cast<std::size_t>(layer.band);
            if(seen[i])throw std::invalid_argument("Duplicate cloud band");
            seen[i]=true;next[i]=layer;
        }
        layers_=next;configured_=true;
    }
    void clear() noexcept{layers_={};configured_=false;}
    double aggregate_coverage() const noexcept {
        if(!configured_)return 0.;
        double transparent=1.;
        for(auto const& x:layers_)if(x.enabled)
            transparent*=1.-std::clamp(x.coverage*x.density,0.,1.);
        return 1.-transparent;
    }
    static SkyCloudProfile parse(std::string_view xml){
        if(xml.empty()||xml.size()>64u*1024u ||
           xml.find("<!")!=std::string_view::npos)
            throw std::invalid_argument("Unsafe cloud XML");
        boost::property_tree::ptree tree;
        std::istringstream stream{std::string(xml)};
        boost::property_tree::read_xml(stream,tree,
            boost::property_tree::xml_parser::trim_whitespace);
        if(tree.size()!=1||!tree.get_child_optional("cloudProfile"))
            throw std::invalid_argument("cloudProfile root required");
        auto const& root=tree.get_child("cloudProfile");
        if(root.get<int>("<xmlattr>.version")!=1)
            throw std::invalid_argument("Unknown cloud profile version");
        std::vector<SkyCloudLayer> layers;
        for(auto const& [name,node]:root){
            if(name=="<xmlattr>")continue;
            if(name!="layer")throw std::invalid_argument("Unknown cloud node");
            auto const& a=node.get_child("<xmlattr>");
            SkyCloudLayer layer{};
            const auto band=a.get<std::string>("band");
            if(band=="low")layer.band=SkyCloudBand::Low;
            else if(band=="cirrus")layer.band=SkyCloudBand::Cirrus;
            else if(band=="anvil")layer.band=SkyCloudBand::Anvil;
            else throw std::invalid_argument("Unknown cloud band");
            layer.enabled=a.get<bool>("enabled",true);
            layer.bottom_km=a.get<double>("bottomKm");
            layer.top_km=a.get<double>("topKm");
            layer.coverage=a.get<double>("coverage");
            layer.density=a.get<double>("density",1.);
            layer.wind_x=a.get<double>("windX",1.);
            layer.wind_z=a.get<double>("windZ",.25);
            layer.light_scattering=a.get<double>("lightScattering",1.);
            layers.push_back(layer);
        }
        SkyCloudProfile result;
        result.configure(std::move(layers));
        return result;
    }
private:
    std::array<SkyCloudLayer,max_layers> layers_{};
    bool configured_=false;
};
} // namespace northstarcpp
