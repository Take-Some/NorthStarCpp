#pragma once
// Authored cloud bands belong to SkyEnvironment, not to a renderer backend.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <locale>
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
    static constexpr unsigned format_version=1;
    static constexpr double reference_coverage=.3;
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
    std::array<SkyCloudLayer,max_layers> effective_layers(double coverage) const noexcept {
        coverage=std::clamp(coverage,0.,1.);
        auto layers=layers_;
        // Preserve each authored band at the default sky coverage and move
        // its occupied fraction towards empty or full as weather changes.
        // Optical density and altitude remain independent authoring controls.
        for(auto& layer:layers) {
            if(!layer.enabled || layer.coverage<=0.)continue;
            if(coverage<=reference_coverage) {
                layer.coverage*=coverage/reference_coverage;
            } else {
                const auto fill=(coverage-reference_coverage)/(1.-reference_coverage);
                layer.coverage+=(1.-layer.coverage)*fill;
            }
        }
        return layers;
    }
    static double aggregate_coverage(std::array<SkyCloudLayer,max_layers> const& layers) noexcept {
        double uncovered=1.;
        for(auto const& layer:layers)
            if(layer.enabled && layer.density>0.)uncovered*=1.-layer.coverage;
        return 1.-uncovered;
    }
    double aggregate_coverage() const noexcept {return aggregate_coverage(layers_);}
    // Persist authoring data, not weather-adjusted snapshot coverage. The
    // canonical band order and explicit disabled bands also preserve sparse
    // profiles when an editor saves and reloads them.
    std::string serialize() const {
        if(!configured_)
            throw std::invalid_argument("Cannot serialize an unconfigured cloud profile");
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream<<std::setprecision(std::numeric_limits<double>::max_digits10);
        stream<<"<cloudProfile version=\""<<format_version<<"\">\n";
        constexpr std::array<char const*,max_layers> names{"low","cirrus","anvil"};
        for(auto const& layer:layers_) {
            validate(layer);
            stream<<"  <layer band=\""<<names[static_cast<std::size_t>(layer.band)]
                <<"\" enabled=\""<<(layer.enabled?"true":"false")
                <<"\" bottomKm=\""<<layer.bottom_km<<"\" topKm=\""<<layer.top_km
                <<"\" coverage=\""<<layer.coverage<<"\" density=\""<<layer.density
                <<"\" windX=\""<<layer.wind_x<<"\" windZ=\""<<layer.wind_z
                <<"\" lightScattering=\""<<layer.light_scattering<<"\"/>\n";
        }
        stream<<"</cloudProfile>\n";
        return stream.str();
    }
    static SkyCloudProfile parse(std::string_view xml){
        if(xml.empty()||xml.size()>64u*1024u || xml.find('\0')!=std::string_view::npos ||
           xml.find("<!")!=std::string_view::npos)
            throw std::invalid_argument("Unsafe cloud XML");
        boost::property_tree::ptree tree;
        std::istringstream stream{std::string(xml)};
        stream.imbue(std::locale::classic());
        boost::property_tree::read_xml(stream,tree,
            boost::property_tree::xml_parser::trim_whitespace);
        if(tree.size()!=1||!tree.get_child_optional("cloudProfile"))
            throw std::invalid_argument("cloudProfile root required");
        auto const& root=tree.get_child("cloudProfile");
        if(!root.data().empty())
            throw std::invalid_argument("Unexpected cloud profile text");
        auto const& attributes=root.get_child("<xmlattr>");
        validate_attributes(attributes,{"version"});
        if(read_number<int>(attributes,"version")!=static_cast<int>(format_version))
            throw std::invalid_argument("Unknown cloud profile version");
        std::vector<SkyCloudLayer> layers;
        for(auto const& [name,node]:root){
            if(name=="<xmlattr>")continue;
            if(name!="layer")throw std::invalid_argument("Unknown cloud node");
            if(!node.data().empty() || node.size()!=1 ||
               node.begin()->first!="<xmlattr>")
                throw std::invalid_argument("Cloud layer must contain only attributes");
            auto const& a=node.get_child("<xmlattr>");
            validate_attributes(a,{"band","enabled","bottomKm","topKm","coverage",
                                   "density","windX","windZ","lightScattering"});
            SkyCloudLayer layer{};
            const auto band=a.get<std::string>("band");
            if(band=="low")layer.band=SkyCloudBand::Low;
            else if(band=="cirrus")layer.band=SkyCloudBand::Cirrus;
            else if(band=="anvil")layer.band=SkyCloudBand::Anvil;
            else throw std::invalid_argument("Unknown cloud band");
            // Defaults apply only to absent fields. A malformed present value
            // must not silently become a plausible-looking default on load.
            if(auto enabled=a.get_optional<std::string>("enabled")) {
                const auto first=enabled->find_first_not_of(" \t\r\n");
                const auto last=enabled->find_last_not_of(" \t\r\n");
                const auto flag=first==std::string::npos?std::string{}:
                    enabled->substr(first,last-first+1);
                if(flag=="true")layer.enabled=true;
                else if(flag=="false")layer.enabled=false;
                else {
                    const auto numeric=read_number<int>(a,"enabled");
                    if(numeric!=0 && numeric!=1)
                        throw std::invalid_argument("Invalid cloud enabled flag");
                    layer.enabled=numeric!=0;
                }
            } else layer.enabled=true;
            layer.bottom_km=read_number<double>(a,"bottomKm");
            layer.top_km=read_number<double>(a,"topKm");
            layer.coverage=read_number<double>(a,"coverage");
            if(a.get_child_optional("density"))layer.density=read_number<double>(a,"density");
            if(a.get_child_optional("windX"))layer.wind_x=read_number<double>(a,"windX");
            if(a.get_child_optional("windZ"))layer.wind_z=read_number<double>(a,"windZ");
            if(a.get_child_optional("lightScattering"))
                layer.light_scattering=read_number<double>(a,"lightScattering");
            layers.push_back(layer);
        }
        SkyCloudProfile result;
        result.configure(std::move(layers));
        return result;
    }
private:
    static void validate_attributes(boost::property_tree::ptree const& attributes,
                                    std::initializer_list<std::string_view> allowed) {
        std::vector<std::string> seen;
        for(auto const& [name,node]:attributes) {
            if(!node.empty() || std::find(allowed.begin(),allowed.end(),name)==allowed.end())
                throw std::invalid_argument("Unknown cloud attribute: "+name);
            if(std::find(seen.begin(),seen.end(),name)!=seen.end())
                throw std::invalid_argument("Duplicate cloud attribute: "+name);
            seen.push_back(name);
        }
    }
    template<class Number>
    static Number read_number(boost::property_tree::ptree const& attributes,char const* name) {
        auto text=attributes.get_optional<std::string>(name);
        if(!text)throw std::invalid_argument(std::string("Missing cloud attribute: ")+name);
        // XML numbers always use a decimal point, regardless of editor locale.
        std::istringstream stream{*text};
        stream.imbue(std::locale::classic());
        Number result{};
        if(!(stream>>result))
            throw std::invalid_argument(std::string("Invalid cloud number: ")+name);
        stream>>std::ws;
        if(!stream.eof())
            throw std::invalid_argument(std::string("Invalid cloud number: ")+name);
        return result;
    }
    std::array<SkyCloudLayer,max_layers> layers_{};
    bool configured_=false;
};
} // namespace northstarcpp
