// NorthStarCpp provider-neutral Material Graph HLSL variant validation.
// Accept legacy expression defines or structurally validated typed SSA locals.
#pragma once
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <string_view>
namespace northstarcpp::shaders {
// Validate the restricted, compiler-produced SSA statement macro. Reject
// preprocessor continuations, blocks, arbitrary identifiers and statements.
// The shader compiler only receives this whitelisted local-float4 DSL.
inline unsigned validate_material_ssa(std::string_view line) {
    constexpr std::string_view prefix="#define NS_GRAPH_EXEC(p) ";
    if(line.rfind(prefix,0)!=0)
        throw std::invalid_argument("Malformed Material Graph SSA directive");
    auto const code=line.substr(prefix.size());
    unsigned count=0;
    std::size_t cursor=0;
    constexpr std::string_view symbols[]={
        "float4","factors","base_color","present","base_map","normal_map",
        "Sample",
        "rough_map","metal_map","emissive_map","material_sampler","p","uv",
        "x","y","z","w","r","g","b","a","u",
        "xy","xyz","xyzw","rgb","rgba",
        "pow","abs","normalize","saturate","frac","floor","ceil","sqrt",
        "min","max","dot","lerp","clamp","sin","cos",
        "length","distance","cross","step","smoothstep"};
    while(cursor<code.size()) {
        while(cursor<code.size()&&code[cursor]==' ')++cursor;
        if(cursor==code.size())break;
        if(count>=256)throw std::invalid_argument("SSA instruction budget exceeded");
        auto const semi=code.find(';',cursor);
        if(semi==std::string_view::npos)
            throw std::invalid_argument("Unterminated SSA assignment");
        auto const statement=code.substr(cursor,semi-cursor);
        auto const expected="float4 ns_g"+std::to_string(count)+"=";
        if(statement.rfind(expected,0)!=0)
            throw std::invalid_argument("SSA must declare ordered float4 locals");
        auto const expression=statement.substr(expected.size());
        if(expression.empty()||expression.size()>8192)
            throw std::invalid_argument("Invalid SSA instruction expression length");
        for(std::size_t i=0;i<expression.size();) {
            unsigned char c=static_cast<unsigned char>(expression[i]);
            if(std::isalpha(c)||c=='_') {
                auto const start=i++;
                while(i<expression.size()) {
                    auto const next=static_cast<unsigned char>(expression[i]);
                    if(!std::isalnum(next)&&next!='_')break;
                    ++i;
                }
                auto const token=expression.substr(start,i-start);
                if(token.rfind("ns_g",0)==0) {
                    auto const number=token.substr(4);
                    if(number.empty()||number.size()>3||
                       std::any_of(number.begin(),number.end(),[](char x){
                           return x<'0'||x>'9';
                       })||std::stoul(std::string(number))>=count)
                        throw std::invalid_argument("SSA references uninitialized local");
                }else if(std::none_of(std::begin(symbols),std::end(symbols),
                             [&](std::string_view s){return token==s;})) {
                    throw std::invalid_argument("SSA expression uses disallowed identifier");
                }
            }else {
                if(!std::isdigit(c)&&
                   std::string_view(" _.,()+-*/?:<>=!&|").find(char(c))==
                       std::string_view::npos)
                    throw std::invalid_argument("SSA expression uses invalid token");
                ++i;
            }
        }
        ++count;
        cursor=semi+1;
    }
    if(!count)throw std::invalid_argument("Empty SSA program");
    return count;
}

inline std::string material_shader_prefix(const char* bytes,unsigned count,
                                          unsigned blend,float cutoff)
{
    if(blend>4 || !(cutoff>=0.f && cutoff<=1.f))
        throw std::invalid_argument("Invalid material blend policy");
    if(count>64u*1024u || (count&&!bytes))
        throw std::invalid_argument("Invalid Material Graph shader byte count");
    std::string result="#define NS_BLEND_MODE "+std::to_string(blend)+"\n";
    result+="#define NS_ALPHA_CUTOFF "+std::to_string(cutoff)+"\n";
    if(!count)return result;
    std::string shader(bytes,bytes+count);
    // Exact internal variant marker, no arbitrary shader source.
    if(shader=="#define NS_TERRAIN_SPLAT 1\n")return result+shader;
    std::size_t pos=0;
    unsigned lines=0;
    unsigned ssa_count=0;
    while(pos<shader.size()) {
        auto end=shader.find('\n',pos);
        if(end==std::string::npos)end=shader.size();
        auto line=shader.substr(pos,end-pos);
        if(line.rfind("#define NS_GRAPH_EXEC(p) ",0)==0) {
            if(lines!=0 || ssa_count!=0)
                throw std::invalid_argument("SSA directive must precede outputs");
            ssa_count=validate_material_ssa(line);
            result+=line+"\n";
            pos=end+1;
            continue;
        }
        static constexpr std::string_view allowed[]{
            "#define NS_GRAPH_BASE(p) (",
            "#define NS_GRAPH_ROUGH(p) (",
            "#define NS_GRAPH_METAL(p) (",
            "#define NS_GRAPH_EMISSIVE(p) (",
            "#define NS_GRAPH_OPACITY(p) (",
            "#define NS_GRAPH_AO(p) (",
            "#define NS_GRAPH_CLEARCOAT(p) (",
            "#define NS_GRAPH_SHEEN(p) (",
            "#define NS_GRAPH_NORMAL(p) ("};
        if(++lines>9 || line.size()>8192 ||
           std::none_of(std::begin(allowed),std::end(allowed),
               [&](std::string_view item){return line.rfind(item,0)==0;}))
            throw std::invalid_argument("Material Graph shader has invalid output directive");
        if(ssa_count) {
            // Bound outputs to initialized SSA registers. No arbitrary
            // expressions are allowed alongside an SSA execution block.
            auto const header=*std::find_if(std::begin(allowed),std::end(allowed),
                [&](std::string_view item){return line.rfind(item,0)==0;});
            auto const value=std::string_view(line).substr(header.size());
            if(value.size()<6 || value.substr(0,4)!="ns_g" ||
               value.back()!=')')
                throw std::invalid_argument("SSA output must reference a local");
            auto const digits=value.substr(4,value.size()-5);
            if(digits.empty()||digits.size()>3||
               std::any_of(digits.begin(),digits.end(),[](char x){
                   return x<'0'||x>'9';
               })||std::stoul(std::string(digits))>=ssa_count)
                throw std::invalid_argument("SSA output references invalid register");
        }
        for(std::size_t i=0;i<line.size();++i) {
            auto const c=line[i];
            // The validated #define directive must start with '#', but
            // expression bodies must never contain extra preprocessor syntax.
            if(i==0 && c=='#')continue;
            if(!std::isalnum(static_cast<unsigned char>(c)) &&
               std::string_view(" _.,()+-*/?:<>=!&|").find(c)==std::string_view::npos)
                throw std::invalid_argument("Invalid generated HLSL graph expression");
        }
        result+=line+"\n";
        pos=end+1;
    }
    return result;
}
}
