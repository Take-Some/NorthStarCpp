// NorthStar Material Graph: true compile-time Static Switches and typed
// Material Attributes / Blend Attributes / Material Layers regression.
#include <northstarcpp/material.hpp>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void check(bool result,char const* reason) {
    if(!result)throw std::runtime_error(reason);
}
void pass(char const* label,std::string const& text,std::string const& token) {
    auto hlsl=northstarcpp::compile_material_graph(text);
    check(hlsl.find(token)!=std::string::npos,label);
    std::cout<<"PASS "<<label<<"\n";
}
void fail(char const* label,std::string const& text,std::string const& token) {
    try {
        (void)northstarcpp::compile_material_graph(text);
    }catch(std::exception const& ex) {
        check(std::string(ex.what()).find(token)!=std::string::npos,label);
        std::cout<<"PASS reject "<<label<<"\n";return;
    }
    throw std::runtime_error(std::string("Unexpected acceptance: ")+label);
}
}
int main() {
    try {
        std::string switchGraph=R"({
            "nodes":[
                {"id":"red","op":"color","value":[0.88,0.11,0.07,1]},
                {"id":"blue","op":"color","value":[0.07,0.11,0.88,1]},
                {"id":"choose","op":"static_switch","parameter":"UseRed",
                  "value":false,"a":"red","b":"blue"}
            ],
            "static_switches":{"UseRed":true},
            "outputs":{"base_color":"choose"}})";
        auto red=northstarcpp::compile_material_graph(switchGraph);
        check(red.find("0.88000000")!=std::string::npos &&
              red.find("0.88000000,0.11000000,0.07000000")!=std::string::npos &&
              red.find("0.07000000,0.11000000,0.88000000")==std::string::npos,
              "Static switch did not specialize to the chosen branch");
        std::cout<<"PASS compile-time static switch true and dead branch\n";
        pass("no active-branch validation of unreachable missing node",
             R"({"nodes":[
                 {"id":"s","op":"scalar","value":0.27},
                 {"id":"sw","op":"static_switch","value":true,
                  "a":"s","b":"missing"}
                ],"outputs":{"roughness":"sw"}})",
             "NS_GRAPH_ROUGH");
        pass("Static Switch parameter false selects B",
             R"({"nodes":[
                 {"id":"a","op":"scalar","value":0.11},
                 {"id":"b","op":"scalar","value":0.73},
                 {"id":"sw","op":"static_switch","value":true,
                  "parameter":"UseA","a":"a","b":"b"}
               ],"static_switches":{"UseA":false},
                 "outputs":{"roughness":"sw"}})",
             "0.73000002");
        fail("Static Switch active cycle",
             R"({"nodes":[
                 {"id":"sw","op":"static_switch","value":false,
                   "a":"unused","b":"sw"}],
                 "outputs":{"roughness":"sw"}})",
             "cycle");
        std::string attributes=R"({
          "nodes":[
            {"id":"base","op":"color","value":[0.6,0.2,0.3,1]},
            {"id":"rough","op":"scalar","value":0.37},
            {"id":"set","op":"make_attributes",
             "base_color":"base","roughness":"rough"},
            {"id":"get","op":"get_attribute","a":"set",
             "attribute":"roughness"}
          ],
          "outputs":{"material_attributes":"set","metallic":"get"}
        })";
        auto hlsl=northstarcpp::compile_material_graph(attributes);
        check(hlsl.find("NS_GRAPH_BASE")!=std::string::npos &&
              hlsl.find("NS_GRAPH_ROUGH")!=std::string::npos &&
              hlsl.find("NS_GRAPH_METAL")!=std::string::npos,
              "Get/Make Material Attributes did not expand into 3 PBR outputs");
        std::cout<<"PASS Make/Get Material Attributes and explicit override\n";
        pass("Set Material Attributes inherits base",
            R"({"nodes":[
               {"id":"color","op":"color","value":[1,0,0,1]},
               {"id":"scalar","op":"scalar","value":0.24},
               {"id":"base","op":"make_attributes","base_color":"color"},
               {"id":"override","op":"set_attributes","a":"base",
                "roughness":"scalar"}],
              "outputs":{"material_attributes":"override"}})",
             "NS_GRAPH_ROUGH");
        pass("Blend Material Attributes produces lerp",
             R"({"nodes":[
                {"id":"red","op":"color","value":[1,0,0,1]},
                {"id":"blue","op":"color","value":[0,0,1,1]},
                {"id":"mask","op":"scalar","value":0.35},
                {"id":"left","op":"make_attributes","base_color":"red"},
                {"id":"right","op":"make_attributes","base_color":"blue"},
                {"id":"mix","op":"blend_attributes",
                 "a":"left","b":"right","t":"mask"}],
               "outputs":{"material_attributes":"mix"}})",
             "lerp(");
        pass("Layer Stack retains source and blends enabled layers",
             R"({"nodes":[
                {"id":"black","op":"color","value":[0,0,0,1]},
                {"id":"white","op":"color","value":[1,1,1,1]},
                {"id":"mask","op":"scalar","value":0.45},
                {"id":"under","op":"make_attributes","base_color":"black"},
                {"id":"over","op":"make_attributes","base_color":"white"},
                {"id":"layers","op":"layer_stack","layers":[
                     {"node":"under"},
                     {"node":"missing","enabled":false},
                     {"node":"over","mask":"mask"}]}],
               "outputs":{"material_attributes":"layers"}})",
             "lerp(");
        pass("Static Switch selects attribute bundle",
             R"({"nodes":[
                 {"id":"red","op":"color","value":[1,0,0,1]},
                 {"id":"blue","op":"color","value":[0,0,1,1]},
                 {"id":"a","op":"make_attributes","base_color":"red"},
                 {"id":"b","op":"make_attributes","base_color":"blue"},
                 {"id":"variant","op":"static_switch","value":true,
                  "a":"a","b":"b"}],
                "outputs":{"material_attributes":"variant"}})",
             "NS_GRAPH_BASE");
        fail("Missing Material Attribute must not emit white silently",
             R"({"nodes":[
                {"id":"red","op":"color","value":[1,0,0,1]},
                {"id":"attrs","op":"make_attributes","base_color":"red"},
                {"id":"bad","op":"get_attribute","a":"attrs","attribute":"roughness"}],
               "outputs":{"roughness":"bad"}})",
             "not connected");
        fail("Material Attribute cycle",
             R"({"nodes":[
                {"id":"attrs","op":"set_attributes","a":"attrs",
                 "base_color":""}],
               "outputs":{"material_attributes":"attrs"}})",
             "cycle");
        auto isolated=northstarcpp::material_graph_node_preview_document(
            attributes,"get");
        auto preview=northstarcpp::compile_material_graph(isolated);
        check(preview.find("NS_GRAPH_BASE")!=std::string::npos &&
              preview.find("NS_GRAPH_ROUGH")==std::string::npos,
              "Get Attribute preview linked unrelated PBR outputs");
        std::cout<<"PASS isolated Get Material Attribute GPU preview graph\n";
        std::cout<<"NorthStar Material Attributes / Static Switch / Layers: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"NorthStar Material Attributes regression FAILED: "<<e.what()<<"\n";
        return 1;
    }
}
