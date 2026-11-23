#pragma once
// .nroads v1 project-authored directed lane graph; no source-game dependencies.
#include "vehicle_road_graph.hpp"
#include <boost/property_tree/xml_parser.hpp>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
namespace northstarcpp::vehicle_traffic {
inline RoadGraph parse_road_graph_xml(std::string_view bytes) {
    if(bytes.empty()||bytes.size()>1048576u)
        throw std::invalid_argument("Vehicle road graph exceeds 1 MiB");
    std::istringstream source{std::string(bytes)};
    source.imbue(std::locale::classic());
    boost::property_tree::ptree tree;
    boost::property_tree::read_xml(source,tree,
        boost::property_tree::xml_parser::no_comments);
    auto const& root=tree.get_child("NorthStarRoadGraph");
    if(root.get<unsigned>("<xmlattr>.version")!=1u)
        throw std::invalid_argument("Unsupported .nroads version");
    RoadGraph graph;
    for(auto const& item:root) {
        if(item.first=="<xmlattr>")continue;
        if(item.first!="Node"&&item.first!="Link"&&item.first!="Signal")
            throw std::invalid_argument("Unknown road graph XML element");
        if(item.first=="Node") {
            auto const& a=item.second;
            graph.add_node(a.get<std::uint32_t>("<xmlattr>.id"),
                           a.get<float>("<xmlattr>.x"),
                           a.get<float>("<xmlattr>.z"));
        }
    }
    for(auto const& item:root) {
        if(item.first=="Signal") {
            auto const& a=item.second;
            graph.add_signal({a.get<std::uint32_t>("<xmlattr>.id"),
                              a.get<float>("<xmlattr>.green"),
                              a.get<float>("<xmlattr>.yellow"),
                              a.get<float>("<xmlattr>.red"),
                              a.get<float>("<xmlattr>.offset",0.f)});
            continue;
        }
        if(item.first!="Link")continue;
        auto const& a=item.second;
        auto const enabled=a.get<unsigned>("<xmlattr>.enabled",1u);
        if(enabled>1)throw std::invalid_argument("Road enabled must be 0 or 1");
        auto const maneuver=a.get<unsigned>("<xmlattr>.lane_change",0);
        if(maneuver>2)throw std::invalid_argument("Unknown lane maneuver");
        graph.add_link(a.get<std::uint32_t>("<xmlattr>.from"),
                       a.get<std::uint32_t>("<xmlattr>.to"),
                       a.get<float>("<xmlattr>.speed_mps"),
                       enabled!=0,
                       a.get<std::uint32_t>("<xmlattr>.signal",0u),
                       a.get<std::uint32_t>("<xmlattr>.lane",0u),
                       static_cast<std::uint8_t>(maneuver),
                       a.get<float>("<xmlattr>.lane_width",3.5f));
    }
    return graph;
}
} // namespace northstarcpp::vehicle_traffic
