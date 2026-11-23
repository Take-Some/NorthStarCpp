// Native NorthStar material-attribute/layer DAG lowering.
//
// Unreal Engine 5.3 uses a typed FMaterialAttributes object. NorthStar's
// renderer exposes nine PBR output macros, so lower semantic attribute
// bundles to those scalar/vector expressions before typed SSA compilation.
// No UE/Slate code is linked or copied, and no extra runtime shader ABI
// is required. Only compiler-reachable attributes are expanded.
#pragma once
#include <boost/property_tree/ptree.hpp>
#include <array>
#include <map>
#include <set>
#include <string>
#include <stdexcept>
#include <vector>
#include <cstddef>

namespace northstarcpp::material_graph_detail {
using AttrTree=boost::property_tree::ptree;
inline bool material_attribute_name(std::string const& name) {
    static constexpr std::array<char const*,9> allowed{
        "base_color","roughness","metallic","emissive","opacity",
        "ambient_occlusion","clearcoat","sheen","normal"};
    for(auto const* value:allowed)if(name==value)return true;
    return false;
}
struct AttributeLowerer {
    AttrTree& root;
    std::map<std::string,AttrTree> index;
    std::vector<AttrTree> generated;
    std::set<std::string> active;
    std::map<std::string,std::string> memo;
    std::size_t nextGeneratedId=0;
    explicit AttributeLowerer(AttrTree& doc):root(doc) {
        if(auto original=root.get_child_optional("nodes")) {
            for(auto const& [tag,node]:*original) {
                if(!tag.empty())throw std::invalid_argument(
                    "Material Attributes nodes must be a JSON array");
                auto id=node.get<std::string>("id","");
                if(id.empty()||!index.emplace(id,node).second)
                    throw std::invalid_argument(
                        "Material Attributes have missing/duplicate node ID");
            }
        }
    }
    std::string fresh(std::string op,std::string const& a,
                      std::string const& b,std::string const& t) {
        // Fixed upper bound, including unreachable authored graph branches.
        if(index.size()+generated.size()>=material_graph_limits::max_nodes)
            throw std::invalid_argument("Material Attribute expansion exceeds node budget");
        std::string id;
        do {
            id="ns_attr_"+std::to_string(++nextGeneratedId);
        }while(index.count(id)!=0);
        AttrTree desc;
        desc.put("id",id);desc.put("op",op);
        desc.put("a",a);desc.put("b",b);desc.put("t",t);
        generated.push_back(std::move(desc));
        return id;
    }
    bool static_value(AttrTree const& node) const {
        bool value=node.get<bool>("value",false);
        auto param=node.get<std::string>("parameter","");
        if(!param.empty()) {
            // Shader permutations are fixed at cooking/compilation time.
            // No dynamic pixel-shader condition is emitted.
            if(auto overrides=root.get_child_optional("static_switches"))
                if(auto v=overrides->get_optional<bool>(param))
                    value=*v;
        }
        return value;
    }
    // Returns a concrete typed expression supplying one PBR attribute,
    // or an empty string to inherit the default upstream material value.
    std::string resolve(std::string const& id,std::string const& attr,
                        unsigned depth=0) {
        if(!material_attribute_name(attr))
            throw std::invalid_argument("Unknown Material Attribute: "+attr);
        if(id.empty())return {};
        if(depth>128)
            throw std::invalid_argument("Material Attribute layer depth exceeded");
        auto const key=id+"|"+attr;
        if(auto cached=memo.find(key);cached!=memo.end())return cached->second;
        if(!active.insert(key).second)
            throw std::invalid_argument(
                "Material Attribute dependency cycle at "+id);
        auto found=index.find(id);
        if(found==index.end())
            throw std::invalid_argument("Material Attribute references missing node "+id);
        auto const& node=found->second;
        auto const op=node.get<std::string>("op","");
        std::string result;
        auto direct=[&]() {
            auto value=node.get<std::string>(attr,"");
            if(value.empty())
                if(auto fields=node.get_child_optional("attributes"))
                    value=fields->get<std::string>(attr,"");
            return value;
        };
        if(op=="make_attributes") {
            result=direct();
        }else if(op=="set_attributes") {
            result=direct();
            if(result.empty())
                result=resolve(node.get<std::string>("a",""),attr,depth+1);
        }else if(op=="blend_attributes") {
            auto const a=resolve(node.get<std::string>("a",""),attr,depth+1);
            auto const b=resolve(node.get<std::string>("b",""),attr,depth+1);
            auto const alpha=node.get<std::string>("t","");
            if(a.empty())result=b;
            else if(b.empty())result=a;
            else if(alpha.empty())
                throw std::invalid_argument("Material Attribute blend missing alpha: "+id);
            else result=fresh("lerp",a,b,alpha);
        }else if(op=="layer_stack") {
            auto layers=node.get_child_optional("layers");
            if(!layers)throw std::invalid_argument(
                "Material Layer Stack has no layers: "+id);
            for(auto const& [tag,layer]:*layers) {
                if(!tag.empty())
                    throw std::invalid_argument("Layer Stack must be a JSON array");
                if(!layer.get<bool>("enabled",true))continue;
                auto const ref=layer.get<std::string>("node","");
                auto const top=resolve(ref,attr,depth+1);
                if(top.empty())continue;
                auto const mask=layer.get<std::string>("mask","");
                if(result.empty()||mask.empty())result=top;
                else result=fresh("lerp",result,top,mask);
            }
        }else if(op=="static_switch") {
            auto branch=static_value(node)?"a":"b";
            result=resolve(node.get<std::string>(branch,""),attr,depth+1);
        }else if(op=="reroute") {
            result=resolve(node.get<std::string>("a",""),attr,depth+1);
        }else {
            throw std::invalid_argument(
                "Material Attribute expected an attribute bundle at "+id+
                " but received "+op);
        }
        active.erase(key);
        memo.emplace(key,result);
        return result;
    }
    void lower() {
        auto* original=root.get_child_optional("nodes").get_ptr();
        if(!original)return;
        // A Get Attribute expression exposes a single typed numeric pin.
        // Retain its authored ID for correct diagnostics and graph selection.
        for(auto& [tag,node]:*original) {
            auto const op=node.get<std::string>("op","");
            if(op!="get_attribute")continue;
            auto const attr=node.get<std::string>("attribute","");
            auto const bundle=node.get<std::string>("a","");
            auto value=resolve(bundle,attr);
            if(value.empty())
                throw std::invalid_argument(
                    "Material Graph node "+node.get<std::string>("id","")+
                    ": Attribute "+attr+" is not connected");
            node.put("op","reroute");
            node.put("a",value);
            node.erase("attribute");
        }
        AttrTree outputs;
        if(auto old=root.get_child_optional("outputs"))outputs=*old;
        std::string master=outputs.get<std::string>("material_attributes","");
        if(master.empty())master=root.get<std::string>("material_attributes","");
        outputs.erase("material_attributes");
        if(!master.empty()) {
            for(auto const* name:std::array<char const*,9>{
                "base_color","roughness","metallic","emissive","opacity",
                "ambient_occlusion","clearcoat","sheen","normal"}) {
                if(!outputs.get<std::string>(name,"").empty())continue;
                auto source=resolve(master,name);
                if(!source.empty())outputs.put(name,source);
            }
        }
        root.put_child("outputs",outputs);
        for(auto& node:generated)
            original->push_back({"",std::move(node)});
    }
};
inline void expand_material_attributes(AttrTree& root) {
    AttributeLowerer lowerer(root);
    lowerer.lower();
}
} // namespace northstarcpp::material_graph_detail
