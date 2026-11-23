#include <northstarcpp/landscape_entity.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace northstarcpp::world {
namespace {
namespace pt=boost::property_tree;
bool safe_ref(std::string const& ref,std::string const& prefix) {
    return ref.size()>=prefix.size()+4 && ref.size()<=300 &&
        ref.compare(0,prefix.size(),prefix)==0 &&
        ref.find("..")==std::string::npos &&
        ref.find('\\')==std::string::npos &&
        ref.find(':')==std::string::npos &&
        ref.find_first_of("<>\"'\r\n\t")==std::string::npos;
}
}
void validate_landscape(LandscapeDefinition const& d) {
    d.terrain.validate();
    if(d.components_x<1||d.components_x>256||
       d.components_z<1||d.components_z>256||
       std::uint64_t(d.components_x)*d.components_z>4096)
        throw std::invalid_argument("Landscape component grid exceeds limit");
    if(!safe_ref(d.asset,"assets/streaming/") ||
       d.asset.size()<13 ||
       d.asset.substr(d.asset.size()-13)!=".nterrain.xml")
        throw std::invalid_argument("Landscape must reference a safe project .nterrain.xml");
    if(!safe_ref(d.material,"materials/") ||
       d.material.find(".ymat")==std::string::npos)
        throw std::invalid_argument("Landscape requires project YMAT reference");
}
SceneComponentBlob encode_landscape_component(
    std::uint64_t entity,LandscapeDefinition const& d) {
    validate_landscape(d);
    if(entity==0)throw std::invalid_argument("Landscape entity cannot be scene root");
    pt::ptree root,settings,tree;
    root.put("<xmlattr>.version",1);
    root.put("<xmlattr>.asset",d.asset);
    root.put("<xmlattr>.material",d.material);
    root.put("<xmlattr>.componentsX",d.components_x);
    root.put("<xmlattr>.componentsZ",d.components_z);
    settings.put("<xmlattr>.seed",d.terrain.seed);
    settings.put("<xmlattr>.width",d.terrain.width_m);
    settings.put("<xmlattr>.renderQuads",d.terrain.quads_per_axis);
    settings.put("<xmlattr>.sectionsPerAxis",d.terrain.sections_per_axis);
    settings.put("<xmlattr>.collisionQuads",d.terrain.collision_quads);
    settings.put("<xmlattr>.radius",d.terrain.radius);
    settings.put("<xmlattr>.maxLod",d.terrain.max_lod);
    settings.put("<xmlattr>.baseHeight",d.terrain.base_height_m);
    settings.put("<xmlattr>.verticalScale",d.terrain.vertical_scale_m);
    settings.put("<xmlattr>.skirtDepth",d.terrain.skirt_depth_m);
    root.add_child("Settings",settings);
    tree.add_child("Landscape",root);
    std::ostringstream bytes;
    pt::write_xml(bytes,tree,pt::xml_writer_make_settings<std::string>(' ',2));
    return {entity,landscape_component_type,1,bytes.str()};
}
LandscapeDefinition decode_landscape_component(SceneComponentBlob const& component) {
    if(component.type!=landscape_component_type ||
       component.version!=1 || component.entity_id==0 ||
       component.payload.size()>8192)
        throw std::invalid_argument("Invalid Landscape component envelope");
    pt::ptree tree;std::istringstream stream(component.payload);
    pt::read_xml(stream,tree);
    auto const& root=tree.get_child("Landscape");
    if(root.get<unsigned>("<xmlattr>.version")!=1)
        throw std::invalid_argument("Unsupported Landscape component version");
    LandscapeDefinition d;
    d.asset=root.get<std::string>("<xmlattr>.asset");
    d.material=root.get<std::string>("<xmlattr>.material");
    d.components_x=root.get<std::uint32_t>("<xmlattr>.componentsX");
    d.components_z=root.get<std::uint32_t>("<xmlattr>.componentsZ");
    auto const& s=root.get_child("Settings");
    d.terrain.seed=s.get<std::uint32_t>("<xmlattr>.seed");
    d.terrain.width_m=s.get<double>("<xmlattr>.width");
    d.terrain.quads_per_axis=s.get<std::uint32_t>("<xmlattr>.renderQuads");
    d.terrain.sections_per_axis=s.get<std::uint32_t>("<xmlattr>.sectionsPerAxis",1);
    d.terrain.collision_quads=s.get<std::uint32_t>("<xmlattr>.collisionQuads");
    d.terrain.radius=s.get<std::uint32_t>("<xmlattr>.radius");
    d.terrain.max_lod=s.get<std::uint32_t>("<xmlattr>.maxLod");
    d.terrain.base_height_m=s.get<double>("<xmlattr>.baseHeight");
    d.terrain.vertical_scale_m=s.get<double>("<xmlattr>.verticalScale");
    d.terrain.skirt_depth_m=s.get<double>("<xmlattr>.skirtDepth");
    validate_landscape(d);
    return d;
}
} // namespace northstarcpp::world
