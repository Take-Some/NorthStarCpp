// NorthStar Material Graph compiler — typed DAG to SSA/CSE shader locals.
// No direct HLSL from project files is accepted.
#include <northstarcpp/material.hpp>
#include <boost/property_tree/json_parser.hpp>
#include "material_attributes_expand.hpp"
#include "material_expression_registry.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <functional>
#include <map>
#include <optional>
#include <limits>
#include <utility>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace northstarcpp {
namespace {
using Tree=boost::property_tree::ptree;
struct Node {
    std::string id,op,a,b,t,slot,parameter,component,to;
    bool static_value=false;
    std::array<float,4> value{0,0,0,1};
};
bool identifier(std::string const& text) {
    if(text.empty()||text.size()>48)return false;
    for(unsigned char c:text)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'))return false;
    return true;
}
std::string num(float x) {
    if(!std::isfinite(x)||std::abs(x)>64)
        throw std::invalid_argument("Graph scalar must be finite in [-64,64]");
    std::ostringstream out;
    out<<std::setprecision(8)<<std::fixed<<x;
    return out.str();
}
std::string value4(std::array<float,4> const& v) {
    return "float4("+num(v[0])+","+num(v[1])+","+num(v[2])+","+num(v[3])+")";
}
std::array<float,4> parse_value(Tree const& field) {
    std::array<float,4> out{0,0,0,1};
    if(field.empty()) {
        out.fill(field.get_value<float>());
    }else {
        if(field.size()<2||field.size()>4)
            throw std::invalid_argument("Graph vector must contain 2..4 numbers");
        std::size_t n=0;
        for(auto const& [key,val]:field) {
            if(!key.empty())throw std::invalid_argument("Graph vector must be an array");
            out[n++]=val.get_value<float>();
        }
    }
    for(float c:out)(void)num(c);
    return out;
}
std::string texture(std::string const& slot) {
    static constexpr std::array<char const*,5> names{
        "base_color","normal","roughness","metallic","emissive"};
    static constexpr std::array<char const*,5> samplers{
        "base_map","normal_map","rough_map","metal_map","emissive_map"};
    for(unsigned i=0;i<5;++i)if(slot==names[i]) {
        return "(((present.x & "+std::to_string(1u<<i)+"u)!=0u) ? "
            +std::string(samplers[i])+".Sample(material_sampler,(p).uv)"
            +" : float4(1,1,1,1))";
    }
    throw std::invalid_argument("Unsupported graph texture slot");
}
std::string parameter(std::string const& name) {
    if(name=="base_color")return "base_color";
    if(name=="roughness")return "float4(factors.x,factors.x,factors.x,factors.x)";
    if(name=="metallic")return "float4(factors.y,factors.y,factors.y,factors.y)";
    if(name=="opacity")return "float4(base_color.a,base_color.a,base_color.a,base_color.a)";
    if(name=="uv")return "float4((p).uv,0,1)";
    throw std::invalid_argument("Unsupported graph material parameter");
}
// Texture Sample has one full RGBA output plus scalar R/G/B/A pins.
// Graph references use "node.r" etc.; the single historic "node" reference
// continues to mean RGBA. Dots are forbidden in authored node IDs.
std::pair<std::string,std::string> texture_reference(
    std::string const& reference) {
    auto const separator=reference.find('.');
    if(separator==std::string::npos)return {reference,{}};
    auto const name=reference.substr(0,separator);
    auto const port=reference.substr(separator+1);
    if(!identifier(name) ||
       (port!="rgba" && port!="r" && port!="g" &&
        port!="b" && port!="a"))
        throw std::invalid_argument(
            "Invalid Texture Sample output reference: "+reference);
    return {name,port};
}
struct Builder {
    std::map<std::string,Node> nodes;
    // Typed SSA program, CSE across node IDs and all output bindings.
    struct SsaValue {
        unsigned width=4;
        std::string opcode,reg,expression;
    };
    std::vector<SsaValue> ir;
    std::unordered_map<std::string,std::string> cse;
    std::unordered_map<std::string,std::string> memo;
    std::unordered_map<std::string,std::array<float,4>> constant_values;
    std::unordered_set<std::string> stack;
    std::unordered_set<std::string> width_stack;
    std::unordered_map<std::string,unsigned> type_widths;
    unsigned expanded=0;
    unsigned width(std::string const& id,unsigned depth=0) {
        auto const [root,port]=texture_reference(id);
        if(!port.empty()) {
            auto const it=nodes.find(root);
            if(it==nodes.end() || it->second.op!="texture")
                throw std::invalid_argument(
                    "Texture Sample output "+id+" has no texture source");
            return port=="rgba"?4u:1u;
        }
        if(depth>material_graph_limits::max_nodes)throw std::invalid_argument("Graph type depth exceeded");
        if(auto it=type_widths.find(id);it!=type_widths.end())return it->second;
        auto it=nodes.find(id);
        if(it==nodes.end())throw std::invalid_argument("Graph references unknown node "+id);
        if(!width_stack.insert(id).second)
            throw std::invalid_argument("Material Graph node "+id+": directed cycle");
        auto const& n=it->second;
        unsigned result=4;
        auto child=[&](std::string const& ref) {
            if(ref.empty())throw std::invalid_argument("Missing connected input");
            return width(ref,depth+1);
        };
        auto combined=[&](unsigned a,unsigned b) -> unsigned {
            if(a!=b&&a!=1&&b!=1)
                throw std::invalid_argument(
                    "Incompatible vector widths; insert an explicit Cast");
            return std::max(a,b);
        };
        try {
            if(n.op=="scalar")result=1;
            else if(n.op=="vector2")result=2;
            else if(n.op=="vector3")result=3;
            else if(n.op=="color"||n.op=="texture")result=4;
            else if(n.op=="parameter") {
                if(n.parameter=="uv")result=2;
                else if(n.parameter=="roughness"||n.parameter=="metallic"||
                        n.parameter=="opacity")result=1;
                else if(n.parameter=="base_color")result=4;
                else throw std::invalid_argument("Unsupported material parameter");
            }else if(n.op=="add"||n.op=="multiply"||n.op=="subtract"||
                     n.op=="divide"||n.op=="min"||n.op=="max"||n.op=="power"||
                     n.op=="step") {
                result=combined(child(n.a),child(n.b));
            }else if(n.op=="clamp"||n.op=="smoothstep") {
                result=combined(child(n.a),child(n.b));
                result=combined(result,child(n.t));
            }else if(n.op=="lerp") {
                result=combined(child(n.a),child(n.b));
                unsigned t=child(n.t);
                if(t!=1 && t!=result)
                    throw std::invalid_argument("Lerp factor has incompatible width");
            }else if(n.op=="one_minus"||n.op=="saturate"||n.op=="abs"||
                     n.op=="floor"||n.op=="ceil"||n.op=="frac"||
                     n.op=="sine"||n.op=="cosine"||n.op=="sqrt") {
                result=child(n.a);
            }else if(n.op=="normalize") {
                result=child(n.a);
                if(result<2)throw std::invalid_argument(
                    "Normalize requires vector2, vector3 or vector4");
            }else if(n.op=="length") {
                auto a=child(n.a);
                if(a<2)throw std::invalid_argument(
                    "Length requires vector2, vector3 or vector4");
                result=1;
            }else if(n.op=="distance"||n.op=="cross") {
                auto a=child(n.a),b=child(n.b);
                if(a!=b || (n.op=="cross"?a!=3:a<2))
                    throw std::invalid_argument(n.op=="cross"?
                        "Cross requires two vector3 inputs":
                        "Distance requires equal vector widths >=2");
                result=n.op=="cross"?3:1;
            }else if(n.op=="dot") {
                auto a=child(n.a),b=child(n.b);
                if(a!=b || a<2)
                    throw std::invalid_argument("Dot requires equal vector widths >=2");
                result=1;
            }else if(n.op=="component") {
                auto width=child(n.a);
                auto index=std::string("xyzw").find(n.component);
                if(n.component.size()!=1||index==std::string::npos||index>=width)
                    throw std::invalid_argument("Component exceeds input vector width");
                result=1;
            }else if(n.op=="reroute"||n.op=="static_switch") {
                result=child(n.op=="reroute"?n.a:
                             (n.static_value?n.a:n.b));
            }else if(n.op=="type_assert") {
                result=child(n.a);
                unsigned target=0;
                if(n.to=="scalar")target=1;
                else if(n.to=="vector2")target=2;
                else if(n.to=="vector3")target=3;
                else if(n.to=="vector4")target=4;
                if(target==0||result!=target)
                    throw std::invalid_argument(
                        "Material Function pin requires "+n.to+
                        " but received vector width "+std::to_string(result));
            }else if(n.op=="cast") {
                (void)child(n.a);
                if(n.to=="scalar")result=1;
                else if(n.to=="vector2")result=2;
                else if(n.to=="vector3")result=3;
                else if(n.to=="vector4")result=4;
                else throw std::invalid_argument("Cast target must be scalar/vector2/3/4");
            }else throw std::invalid_argument("Unsupported typed Material Graph op");
        }catch(std::exception const& error) {
            width_stack.erase(id);
            throw std::invalid_argument("Material Graph node "+id+": "+error.what());
        }
        width_stack.erase(id);
        type_widths.emplace(id,result);
        return result;
    }
    // Conservative constant folding on typed float4 values.
    // Operations with GPU-dependent behavior (texture, normalize, dot,
    // trig, pow, division, sqrt) deliberately remain shader operations.
    // This avoids silently changing IEEE exceptional values or relying on
    // host libm matching a device's approximation.
    std::optional<std::array<float,4>> fold(Node const& n) const {
        auto arg=[&](std::string const& key)
            ->std::optional<std::array<float,4>> {
            auto it=constant_values.find(key);
            if(it==constant_values.end())return std::nullopt;
            return it->second;
        };
        std::array<float,4> result{};
        if(n.op=="scalar"||n.op=="color")result=n.value;
        else if(n.op=="vector2")
            result={n.value[0],n.value[1],0.f,1.f};
        else if(n.op=="vector3")
            result={n.value[0],n.value[1],n.value[2],1.f};
        else if(n.op=="type_assert")return arg(n.a);
        else if(n.op=="one_minus"||n.op=="saturate"||
                n.op=="abs"||n.op=="floor"||n.op=="ceil") {
            auto value=arg(n.a);
            if(!value)return std::nullopt;
            for(unsigned i=0;i<4;++i) {
                auto x=(*value)[i];
                result[i]=n.op=="one_minus"?1.f-x:
                    n.op=="saturate"?std::clamp(x,0.f,1.f):
                    n.op=="abs"?std::abs(x):
                    n.op=="floor"?std::floor(x):std::ceil(x);
            }
        }else if(n.op=="add"||n.op=="subtract"||n.op=="multiply"||
                 n.op=="min"||n.op=="max") {
            auto a=arg(n.a),b=arg(n.b);
            if(!a||!b)return std::nullopt;
            for(unsigned i=0;i<4;++i) {
                result[i]=n.op=="add"?(*a)[i]+(*b)[i]:
                    n.op=="subtract"?(*a)[i]-(*b)[i]:
                    n.op=="multiply"?(*a)[i]*(*b)[i]:
                    n.op=="min"?std::min((*a)[i],(*b)[i]):
                                std::max((*a)[i],(*b)[i]);
            }
        }else return std::nullopt;
        // The authored literal numeric bound applies equally to folded
        // constants. Leave out-of-domain results for the real GPU to compute
        // instead of emitting an invalid/overflowing host literal.
        for(float x:result)
            if(!std::isfinite(x)||std::abs(x)>64.f)return std::nullopt;
        return result;
    }
    std::string emit(std::string const& id,unsigned depth=0) {
        if(depth>material_graph_limits::max_nodes)
            throw std::invalid_argument("Graph complexity depth exceeded");
        auto const [root,port]=texture_reference(id);
        if(!port.empty()) {
            auto const it=nodes.find(root);
            if(it==nodes.end() || it->second.op!="texture")
                throw std::invalid_argument(
                    "Texture Sample output "+id+" has no texture source");
            if(port=="rgba")return emit(root,depth+1);
            if(auto found=memo.find(id);found!=memo.end())
                return found->second;
            auto const base=emit(root,depth+1);
            auto const scalar="(("+base+")."+
                std::string(1,port=="r"?'x':port=="g"?'y':
                                     port=="b"?'z':'w')+")";
            auto const expr="float4("+scalar+","+scalar+","+
                scalar+","+scalar+")";
            auto const key="1:"+expr;
            std::string reg;
            if(auto found=cse.find(key);found!=cse.end())
                reg=found->second;
            else {
                if(ir.size()>=material_graph_limits::max_nodes)
                    throw std::invalid_argument(
                        "Texture Sample output exceeds SSA node budget");
                reg="ns_g"+std::to_string(ir.size());
                cse.emplace(key,reg);
                ir.push_back({1,"texture_channel",reg,expr});
            }
            return memo.emplace(id,std::move(reg)).first->second;
        }
        // Count each unique reachable authored node once, not every DAG
        // edge. Shared dependencies are expected and can be traversed often.
        if(auto it=memo.find(id);it!=memo.end())return it->second;
        if(++expanded>material_graph_limits::max_nodes)
            throw std::invalid_argument("Graph complexity exceeded");
        auto it=nodes.find(id);
        if(it==nodes.end())throw std::invalid_argument("Graph references unknown node "+id);
        if(!stack.insert(id).second)
            throw std::invalid_argument("Graph contains a directed cycle");
        Node const& node=it->second;
        auto child=[&](std::string const& s)->std::string {
            if(s.empty())throw std::invalid_argument("Graph node missing connected input");
            return emit(s,depth+1);
        };
        std::string expression;
        try {
        if(node.op=="scalar"||node.op=="color")expression=value4(node.value);
        else if(node.op=="vector2")
            expression="float4("+num(node.value[0])+","+num(node.value[1])+
                       ",0.0,1.0)";
        else if(node.op=="vector3")
            expression="float4("+num(node.value[0])+","+num(node.value[1])+
                       ","+num(node.value[2])+",1.0)";
        else if(node.op=="parameter")expression=parameter(node.parameter);
        else if(node.op=="texture")expression=texture(node.slot);
        else if(node.op=="add"||node.op=="multiply"||node.op=="subtract"||
                node.op=="divide"||node.op=="min"||node.op=="max"||node.op=="power") {
            auto a=child(node.a),b=child(node.b);
            // Canonical order makes a+b and b+a use the same SSA value.
            // Do not reassociate multiple operations: floating-point
            // algebra is not generally associative.
            if((node.op=="add"||node.op=="multiply"||
                node.op=="min"||node.op=="max") && b<a)
                std::swap(a,b);
            if(node.op=="min"||node.op=="max")
                expression=node.op+"("+a+","+b+")";
            else if(node.op=="power")
                expression="pow(abs("+a+"),"+b+")";
            else {
                auto const* symbol=node.op=="add"?" + ":
                    node.op=="multiply"?" * ":
                    node.op=="subtract"?" - ":" / ";
                expression="("+a+symbol+b+")";
            }
        }else if(node.op=="step") {
            auto edge=child(node.a),x=child(node.b);
            expression="step("+edge+","+x+")";
        }else if(node.op=="smoothstep") {
            auto low=child(node.a),high=child(node.b),x=child(node.t);
            expression="smoothstep("+low+","+high+","+x+")";
        }else if(node.op=="clamp") {
            auto a=child(node.a),b=child(node.b),t=child(node.t);
            expression="clamp("+a+","+b+","+t+")";
        }else if(node.op=="lerp") {
            auto a=child(node.a),b=child(node.b),t=child(node.t);
            expression="lerp("+a+","+b+",saturate("+t+"))";
        }else if(node.op=="one_minus"||node.op=="saturate"||node.op=="abs"||
                 node.op=="floor"||node.op=="ceil"||node.op=="frac"||
                 node.op=="sine"||node.op=="cosine"||node.op=="sqrt") {
            auto a=child(node.a);
            if(node.op=="one_minus")expression="(1.0 - "+a+")";
            else if(node.op=="saturate")expression="saturate("+a+")";
            else if(node.op=="sine"||node.op=="cosine")
                expression=std::string(node.op=="sine"?"sin(":"cos(")+
                    "6.283185307179586*"+a+")";
            else if(node.op=="sqrt")expression="sqrt(abs("+a+"))";
            else expression=node.op+"("+a+")";
        }else if(node.op=="normalize") {
            auto a=child(node.a);
            unsigned const dim=width(node.a);
            std::string components=dim==2?".xy":dim==3?".xyz":".xyzw";
            auto inner="normalize(("+a+")"+components+")";
            expression=dim==2?"float4("+inner+",0.0,1.0)":
                       dim==3?"float4("+inner+",1.0)":"float4("+inner+")";
        }else if(node.op=="length"||node.op=="distance"||
                 node.op=="cross") {
            auto a=child(node.a);
            auto const dim=width(node.a);
            auto const channels=dim==2?".xy":dim==3?".xyz":".xyzw";
            if(node.op=="cross") {
                auto b=child(node.b);
                expression="float4(cross(("+a+").xyz,("+b+").xyz),1.0)";
            }else {
                std::string scalar;
                if(node.op=="length")scalar="length(("+a+")"+channels+")";
                else {
                    auto b=child(node.b);
                    scalar="distance(("+a+")"+channels+",("+b+")"+channels+")";
                }
                expression="float4("+scalar+","+scalar+","+scalar+","+scalar+")";
            }
        }else if(node.op=="dot") {
            auto a=child(node.a),b=child(node.b);
            unsigned const dim=width(node.a);
            auto channels=dim==2?".xy":dim==3?".xyz":".xyzw";
            auto scalar="dot(("+a+")"+channels+",("+b+")"+channels+")";
            expression="float4("+scalar+","+scalar+","+scalar+","+scalar+")";
        }else if(node.op=="component") {
            auto a=child(node.a);
            auto scalar="(("+a+")."+node.component+")";
            expression="float4("+scalar+","+scalar+","+scalar+","+scalar+")";
        }else if(node.op=="reroute"||node.op=="static_switch") {
            expression=child(node.op=="reroute"?node.a:
                             (node.static_value?node.a:node.b));
        }else if(node.op=="type_assert") {
            expression=child(node.a);
        }else if(node.op=="cast") {
            auto a=child(node.a);
            unsigned const old=width(node.a);
            unsigned const new_width=width(id);
            if(new_width==old)expression=a;
            else if(new_width==1) {
                auto scalar="(("+a+").x)";
                expression="float4("+scalar+","+scalar+","+scalar+","+scalar+")";
            }else if(old==1) {
                auto scalar="(("+a+").x)";
                expression="float4("+scalar+","+scalar+","+scalar+","+scalar+")";
            }else if(new_width==2)
                expression="float4(("+a+").xy,0.0,1.0)";
            else if(new_width==3) {
                expression=old==2?"float4(("+a+").xy,0.0,1.0)":
                            "float4(("+a+").xyz,1.0)";
            }else expression=old==2?"float4(("+a+").xy,0.0,1.0)":
                             old==3?"float4(("+a+").xyz,1.0)":a;
        }else throw std::invalid_argument("Unsupported material graph operation");
        if(auto result=fold(node)) {
            expression=value4(*result);
            constant_values.emplace(id,*result);
        }
        if(expression.size()>8192)
            throw std::invalid_argument("Generated graph expression too long");
        }catch(std::exception const& e) {
            stack.erase(id);
            throw std::invalid_argument("Material Graph node "+id+": "+e.what());
        }
        unsigned const result_width=width(id);
        std::string const key=std::to_string(result_width)+":"+expression;
        std::string reg;
        if(auto it=cse.find(key);it!=cse.end())reg=it->second;
        else {
            if(ir.size()>=material_graph_limits::max_nodes)
                throw std::invalid_argument("Compiled Material Graph exceeds SSA budget");
            reg="ns_g"+std::to_string(ir.size());
            cse.emplace(key,reg);
            ir.push_back({result_width,node.op,reg,std::move(expression)});
        }
        stack.erase(id);
        return memo.emplace(id,std::move(reg)).first->second;
    }

    // Backward liveness from material outputs removes constant-folded
    // dependencies and expressions that no longer contribute to a surface.
    // Reindex registers to keep the engine's SSA sandbox validation strict.
    void eliminate_dead(
        std::vector<std::pair<std::string,std::string>>& bindings) {
        auto parse_register=[](std::string const& reg) -> std::size_t {
            if(reg.rfind("ns_g",0)!=0 || reg.size()<5 ||
               reg.size()>8 ||
               std::any_of(reg.begin()+4,reg.end(),
                    [](char c){return c<'0'||c>'9';}))
                throw std::logic_error("Invalid compiler SSA register");
            return std::stoul(reg.substr(4));
        };
        auto each_dependency=[&](std::string const& expr,auto&& visit) {
            std::size_t pos=0;
            while((pos=expr.find("ns_g",pos))!=std::string::npos) {
                if(pos && (std::isalnum(static_cast<unsigned char>(expr[pos-1]))
                           ||expr[pos-1]=='_')) {
                    pos+=4;continue;
                }
                auto end=pos+4;
                while(end<expr.size()&&expr[end]>='0'&&expr[end]<='9')
                    ++end;
                if(end==pos+4 ||
                   (end<expr.size()&&
                    (std::isalnum(static_cast<unsigned char>(expr[end]))
                     ||expr[end]=='_'))) {
                    pos+=4;continue;
                }
                visit(parse_register(expr.substr(pos,end-pos)),pos,end);
                pos=end;
            }
        };
        std::vector<bool> alive(ir.size(),false);
        for(auto const& [macro,reg]:bindings) {
            auto index=parse_register(reg);
            if(index>=alive.size())
                throw std::logic_error("Output references missing SSA value");
            alive[index]=true;
        }
        for(std::size_t i=ir.size();i-->0;) {
            if(!alive[i])continue;
            each_dependency(ir[i].expression,[&](std::size_t dep,
                                                std::size_t,std::size_t) {
                if(dep>=i)
                    throw std::logic_error("SSA dependency is not topological");
                alive[dep]=true;
            });
        }
        std::vector<std::string> renamed(ir.size());
        std::vector<SsaValue> optimized;
        optimized.reserve(ir.size());
        for(std::size_t i=0;i<ir.size();++i) {
            if(!alive[i])continue;
            auto& value=ir[i];
            std::string expression;
            expression.reserve(value.expression.size());
            std::size_t prev=0;
            each_dependency(value.expression,
                [&](std::size_t dep,std::size_t at,std::size_t end) {
                    expression.append(value.expression,prev,at-prev);
                    expression+=renamed[dep];
                    prev=end;
                });
            expression+=value.expression.substr(prev);
            value.expression=std::move(expression);
            renamed[i]="ns_g"+std::to_string(optimized.size());
            value.reg=renamed[i];
            optimized.push_back(std::move(value));
        }
        for(auto& [macro,reg]:bindings) {
            auto const index=parse_register(reg);
            reg=renamed.at(index);
            if(reg.empty())throw std::logic_error("Eliminated live SSA output");
        }
        ir=std::move(optimized);
    }
};
}
std::string material_graph_node_preview_document(
    std::string const& graph_json,std::string const& node_id) {
    auto const [selected_id,selected_port]=texture_reference(node_id);
    if(!identifier(selected_id))
        throw std::invalid_argument("Invalid Material Graph preview node ID");
    if(graph_json.empty() || graph_json.size()>material_graph_limits::max_source_bytes)
        throw std::invalid_argument("Material Graph preview source exceeds CPU byte budget");
    Tree root;
    std::istringstream input(graph_json);
    boost::property_tree::read_json(input,root);
    material_graph_detail::expand_material_attributes(root);
    auto const& raw=root.get_child("nodes");
    std::map<std::string,Tree> index;
    for(auto const& [tag,node]:raw) {
        if(!tag.empty())
            throw std::invalid_argument("Material Graph nodes must be an array");
        auto const id=node.get<std::string>("id","");
        if(!identifier(id)||!index.emplace(id,node).second)
            throw std::invalid_argument(
                "Material Graph preview has duplicate or invalid node ID");
    }
    if(index.find(selected_id)==index.end())
        throw std::invalid_argument(
            "Material Graph preview references unknown node "+node_id);
    if(!selected_port.empty() &&
       index.at(selected_id).get<std::string>("op","")!="texture")
        throw std::invalid_argument(
            "Material Graph preview references non-texture channel "+node_id);
    std::unordered_set<std::string> visited,active;
    std::function<void(std::string const&,unsigned)> collect;
    collect=[&](std::string const& reference,unsigned depth) {
        if(depth>material_graph_limits::max_nodes)
            throw std::invalid_argument("Material Graph preview depth exceeded");
        auto const [id,port]=texture_reference(reference);
        auto const it=index.find(id);
        if(!port.empty() && (it==index.end() ||
                             it->second.get<std::string>("op","")!="texture"))
            throw std::invalid_argument(
                "Material Graph preview has invalid texture channel "+reference);
        if(it==index.end())
            throw std::invalid_argument(
                "Material Graph preview references unknown node "+id);
        if(visited.count(id))return;
        if(!active.insert(id).second)
            throw std::invalid_argument(
                "Material Graph preview contains a directed cycle");
        auto const& node=it->second;
        auto const op=node.get<std::string>("op","");
        auto follow=[&](char const* key) {
            auto const reference=node.get<std::string>(key,"");
            if(!reference.empty())collect(reference,depth+1);
        };
        if(op=="function") {
            if(auto bindings=node.get_child_optional("inputs"))
                for(auto const& [name,value]:*bindings) {
                    if(!identifier(name))
                        throw std::invalid_argument(
                            "Material Function preview has invalid input key");
                    auto const reference=value.get_value<std::string>();
                    if(!reference.empty())collect(reference,depth+1);
                }
        }else if(op=="static_switch") {
            bool state=node.get<bool>("value",false);
            auto name=node.get<std::string>("parameter","");
            if(!name.empty())
                if(auto variants=root.get_child_optional("static_switches"))
                    if(auto override=variants->get_optional<bool>(name))
                        state=*override;
            follow(state?"a":"b");
        }else if(op=="reroute") {
            follow("a");
        }else if(op=="lerp"||op=="clamp") {
            follow("a");follow("b");follow("t");
        }else if(op=="add"||op=="multiply"||op=="dot"||
                 op=="subtract"||op=="divide"||op=="min"||
                 op=="max"||op=="power") {
            follow("a");follow("b");
        }else if(op=="one_minus"||op=="saturate"||op=="normalize"||
                 op=="abs"||op=="floor"||op=="ceil"||op=="frac"||
                 op=="sine"||op=="cosine"||op=="sqrt"||
                 op=="component"||op=="cast"||op=="type_assert") {
            follow("a");
        }
        active.erase(id);
        visited.insert(id);
    };
    collect(node_id,0);
    // Exclude unrelated expressions and Material Functions. The preview
    // cannot fail because a disconnected source graph references a missing
    // function, and its shader compilation cost scales with dependencies.
    Tree pruned;
    for(auto const& [tag,node]:raw) {
        if(visited.count(node.get<std::string>("id")))
            pruned.push_back({"",node});
    }
    root.put_child("nodes",pruned);
    Tree outputs;
    outputs.put("base_color",node_id);
    root.put_child("outputs",outputs);
    // The preview graph is ephemeral; layout/editor groups are irrelevant.
    root.erase("groups");
    std::ostringstream encoded;
    boost::property_tree::write_json(encoded,root,false);
    auto result=encoded.str();
    if(result.size()>material_graph_limits::max_source_bytes)
        throw std::invalid_argument("Material Graph preview exceeds configured CPU budget");
    return result;
}
std::string compile_material_graph(std::string const& json) {
    if(json.empty())return {};
    if(json.size()>material_graph_limits::max_source_bytes)
        throw std::invalid_argument("Material Graph JSON exceeds configured CPU budget");
    Tree root;
    std::istringstream input(json);
    boost::property_tree::read_json(input,root);
    material_graph_detail::expand_material_attributes(root);
    auto const& raw=root.get_child("nodes");
    if(raw.empty()||raw.size()>material_graph_limits::max_nodes)
        throw std::invalid_argument("Material Graph node count exceeds configured CPU budget");
    Builder compiler;
    for(auto const& [name,desc]:raw) {
        if(!name.empty())throw std::invalid_argument("Material graph nodes must be a JSON array");
        Node n;
        n.id=desc.get<std::string>("id");
        n.op=desc.get<std::string>("op");
        if(!identifier(n.id)||!identifier(n.op))
            throw std::invalid_argument("Invalid graph node ID or operation");
        if(!material_expressions::find(n.op))
            throw std::invalid_argument("Unknown Material Expression: "+n.op);
        n.a=desc.get<std::string>("a","");
        n.b=desc.get<std::string>("b","");
        n.t=desc.get<std::string>("t","");
        n.slot=desc.get<std::string>("slot","");
        n.parameter=desc.get<std::string>("parameter","");
        n.component=desc.get<std::string>("component","");
        n.to=desc.get<std::string>("to","");
        if(n.op=="static_switch") {
            n.static_value=desc.get<bool>("value",false);
            if(!n.parameter.empty()) {
                if(!identifier(n.parameter))throw std::invalid_argument(
                    "Invalid static switch parameter identifier");
                if(auto overrides=root.get_child_optional("static_switches"))
                    if(auto value=overrides->get_optional<bool>(n.parameter))
                        n.static_value=*value;
            }
        }
        if(n.op!="static_switch")if(auto v=desc.get_child_optional("value")) {
            if(n.op=="vector2" && v->size()!=2)
                throw std::invalid_argument("Vector2 requires exactly two numbers");
            if(n.op=="vector3" && v->size()!=3)
                throw std::invalid_argument("Vector3 requires exactly three numbers");
            n.value=parse_value(*v);
        }else if(n.op=="vector2"||n.op=="vector3")
            throw std::invalid_argument("Typed vector has no value");
        if(!compiler.nodes.emplace(n.id,std::move(n)).second)
            throw std::invalid_argument("Duplicate Material Graph node ID");
    }
    auto const& outputs=root.get_child("outputs");
    if(outputs.empty()||outputs.size()>9)
        throw std::invalid_argument("Material Graph must have 1..9 output bindings");
    static constexpr std::array<char const*,9> output_names{
        "base_color","roughness","metallic","emissive","opacity",
        "ambient_occlusion","clearcoat","sheen","normal"};
    static constexpr std::array<char const*,9> macros{
        "NS_GRAPH_BASE","NS_GRAPH_ROUGH","NS_GRAPH_METAL",
        "NS_GRAPH_EMISSIVE","NS_GRAPH_OPACITY",
        "NS_GRAPH_AO","NS_GRAPH_CLEARCOAT","NS_GRAPH_SHEEN",
        "NS_GRAPH_NORMAL"};
    std::vector<std::pair<std::string,std::string>> bindings;
    for(auto const& [name,reference]:outputs) {
        auto it=std::find_if(output_names.begin(),output_names.end(),
            [&](char const* match){return name==match;});
        if(it==output_names.end())
            throw std::invalid_argument("Unsupported Material Graph output: "+name);
        compiler.expanded=0;
        auto const output=reference.get_value<std::string>();
        auto const outputWidth=compiler.width(output);
        if(name=="normal" && outputWidth<3)
            throw std::invalid_argument(
                "Material Graph node "+output+
                ": Normal output requires vector3 or vector4");
        auto expression=compiler.emit(output);
        bindings.emplace_back(macros[it-output_names.begin()],expression);
    }
    compiler.eliminate_dead(bindings);
    // Material shaders invoke this *once*, in pixel-shader scope.
    // Later output macros only reference SSA locals, never inline DAGs.
    std::string result="#define NS_GRAPH_EXEC(p) ";
    for(auto const& value:compiler.ir)
        result+="float4 "+value.reg+"="+value.expression+"; ";
    result+="\n";
    for(auto const& [macro,reg]:bindings)
        result+="#define "+macro+"(p) ("+reg+")\n";
    if(result.size()>64u*1024u)
        throw std::invalid_argument("Compiled Material Graph SSA program exceeds 64 KiB");
    return result;
}
} // namespace northstarcpp
