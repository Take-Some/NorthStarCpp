// Compile typed Material Graph HLSL through the Windows shader toolchain.
#include <northstarcpp/material.hpp>
#include "materials/material_hlsl.hpp"
#include "materials/material_variants.hpp"
#include <d3dcompiler.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
void compile(std::string const& source,char const* entry,char const* profile) {
    ID3DBlob* shader=nullptr;
    ID3DBlob* errors=nullptr;
    auto hr=D3DCompile(source.data(),source.size(),"typed-material",
        nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,
        &shader,&errors);
    std::string error;
    if(errors) {
        error.assign(static_cast<char const*>(errors->GetBufferPointer()),
                     errors->GetBufferSize());
        errors->Release();
    }
    if(shader)shader->Release();
    if(FAILED(hr))
        throw std::runtime_error(std::string(entry)+": "+error);
}
}

int main(int argc,char** argv) {
    try {
        auto graph=northstarcpp::compile_material_graph(R"({
          "nodes":[
             {"id":"uv","op":"parameter","parameter":"uv"},
             {"id":"unit","op":"vector2","value":[0.1,0.7]},
             {"id":"sum","op":"add","a":"uv","b":"unit"},
             {"id":"rgba","op":"cast","a":"sum","to":"vector4"},
             {"id":"v","op":"vector3","value":[0.6,0.2,0.8]},
             {"id":"n","op":"normalize","a":"v"},
             {"id":"dot","op":"dot","a":"n","b":"v"},
             {"id":"channel","op":"component","a":"v","component":"y"}
          ],
          "outputs":{
             "base_color":"rgba",
             "roughness":"dot",
             "metallic":"channel",
             "emissive":"n"
          }})");
        std::string shader=graph+northstarcpp::shaders::authored_material_shader;
        compile(shader,"material_vs","vs_5_0");
        compile(shader,"material_ps","ps_5_0");
        compile(shader,"material_gbuffer_ps","ps_5_0");
        // Normal and the extended PBR channels must compile in the actual
        // D3D forward and GBuffer pixel shader entry points, not only emit
        // plausible-looking macro names.
        auto extended=northstarcpp::compile_material_graph(R"({
            "nodes":[
              {"id":"neutral","op":"color","value":[0.5,0.5,1,1]},
              {"id":"rough","op":"scalar","value":0.45}
            ],
            "outputs":{
              "base_color":"neutral","roughness":"rough","metallic":"rough",
              "emissive":"neutral","opacity":"rough","ambient_occlusion":"rough",
              "clearcoat":"rough","sheen":"rough","normal":"neutral"
            }
        })");
        auto validated=northstarcpp::shaders::material_shader_prefix(
            extended.data(),static_cast<unsigned>(extended.size()),0,0.5f);
        if(validated.find("NS_GRAPH_NORMAL(p)")==std::string::npos)
            throw std::runtime_error("Graph normal is missing from the HLSL ABI");
        std::string extendedShader=validated+
            northstarcpp::shaders::authored_material_shader;
        compile(extendedShader,"material_ps","ps_5_0");
        compile(extendedShader,"material_gbuffer_ps","ps_5_0");
        // 239 connected typed DAG nodes: 80 unique vector values, 80
        // vector dot-products and 79 additions. Previously recursive
        // expression expansion exceeded the 16-KiB shader prefix budget.
        std::string large=R"({"nodes":[)";
        std::string accumulator;
        for(int i=0;i<80;++i) {
            if(i)large+=",";
            const auto v="v"+std::to_string(i);
            const auto d="d"+std::to_string(i);
            const auto a="a"+std::to_string(i);
            large+="{\"id\":\""+v+"\",\"op\":\"color\",\"value\":["+
                std::to_string(0.10123+i*0.00913)+","+
                std::to_string(0.20234+i*0.00831)+","+
                std::to_string(0.30345+i*0.00711)+","+
                std::to_string(0.40456+i*0.00313)+"]},";
            large+="{\"id\":\""+d+"\",\"op\":\"dot\",\"a\":\""+v+
                   "\",\"b\":\""+v+"\"}";
            if(!accumulator.empty()) {
                large+=",{\"id\":\""+a+"\",\"op\":\"add\",\"a\":\""+
                    accumulator+"\",\"b\":\""+d+"\"}";
                accumulator=a;
            }else accumulator=d;
        }
        large+="],\"outputs\":{\"roughness\":\""+accumulator+"\"}}";
        const auto largeShader=northstarcpp::compile_material_graph(large);
        if(largeShader.size()<=16384 || largeShader.size()>65536)
            throw std::runtime_error("SSA fixture did not exercise >16KiB output");
        auto const safe=northstarcpp::shaders::material_shader_prefix(
            largeShader.data(),static_cast<unsigned>(largeShader.size()),0,0.5f);
        compile(safe+northstarcpp::shaders::authored_material_shader,
                "material_ps","ps_5_0");
        compile(safe+northstarcpp::shaders::authored_material_shader,
                "material_gbuffer_ps","ps_5_0");
        auto tampered=largeShader;
        auto const instruction=tampered.find("float4 ns_g0=");
        if(instruction==std::string::npos)
            throw std::runtime_error("SSA first register missing");
        tampered.replace(instruction,12,"float4 injected=");
        bool securityRejected=false;
        try {
            (void)northstarcpp::shaders::material_shader_prefix(
                tampered.data(),static_cast<unsigned>(tampered.size()),0,0.5f);
        }catch(std::invalid_argument const&) {
            securityRejected=true;
        }
        if(!securityRejected)
            throw std::runtime_error("SSA shader validator accepted injected statement");
        std::cout<<"Typed SSA / CSE >16KiB HLSL and strict validation: PASS\\n";
        // A graph texture sample exercises the strict SSA identifier
        // whitelist, including the original Texture2D.Sample syntax.
        auto const sample=northstarcpp::compile_material_graph(R"({
          "nodes":[{"id":"tex","op":"texture","slot":"base_color"}],
          "outputs":{"base_color":"tex"}
        })");
        auto const sampleSafe=northstarcpp::shaders::material_shader_prefix(
            sample.data(),static_cast<unsigned>(sample.size()),0,0.5f);
        compile(sampleSafe+northstarcpp::shaders::authored_material_shader,
                "material_ps","ps_5_0");
        auto const channels=northstarcpp::compile_material_graph(R"({
          "nodes":[{"id":"tex","op":"texture","slot":"base_color"}],
          "outputs":{"base_color":"tex.rgba","roughness":"tex.r",
            "metallic":"tex.g","emissive":"tex.b","opacity":"tex.a"}
        })");
        auto const channelSafe=northstarcpp::shaders::material_shader_prefix(
            channels.data(),static_cast<unsigned>(channels.size()),0,0.5f);
        compile(channelSafe+northstarcpp::shaders::authored_material_shader,
                "material_ps","ps_5_0");
        compile(channelSafe+northstarcpp::shaders::authored_material_shader,
                "material_gbuffer_ps","ps_5_0");
        std::cout<<"Texture Sample RGBA/R/G/B/A actual HLSL PS+GBuffer: PASS\n";
        // Material Functions must preserve Texture Sample component refs
        // when binding typed scalar inputs and remapping nested node IDs.
        auto const componentFunction=R"({
          "schema":"northstar.material-function.v1",
          "name":"Scalar Channel",
          "inputs":[{"name":"input","type":"scalar"}],
          "outputs":[{"name":"result","type":"scalar","node":"shift"}],
          "nodes":[
            {"id":"arg","op":"function_input","name":"input"},
            {"id":"shift","op":"one_minus","a":"arg"}
          ]
        })";
        auto const throughFunction=northstarcpp::compile_material_graph_with_functions(
          R"({"nodes":[
            {"id":"tex","op":"texture","slot":"base_color"},
            {"id":"call","op":"function",
             "path":"MaterialFunctions/ScalarChannel.material-function.json",
             "output":"result","inputs":{"input":"tex.r"}}
          ],"outputs":{"roughness":"call"}})",
          [&](std::string const&)->std::string{return componentFunction;});
        auto const functionSafe=northstarcpp::shaders::material_shader_prefix(
            throughFunction.data(),static_cast<unsigned>(throughFunction.size()),
            0,0.5f);
        compile(functionSafe+northstarcpp::shaders::authored_material_shader,
                "material_gbuffer_ps","ps_5_0");
        std::cout<<"Material Function bound Texture Sample scalar channel: PASS\n";
        if(argc==2) {
            auto root=std::filesystem::u8path(argv[1]);
            northstarcpp::MaterialFunctionResolver resolver=[&](std::string const& ref) {
                auto path=root/std::filesystem::u8path(ref);
                if(!std::filesystem::is_regular_file(path) ||
                   std::filesystem::file_size(path)>northstarcpp::material_graph_limits::max_source_bytes)
                    throw std::runtime_error("Material Function HLSL test cannot read "+ref);
                std::ifstream file(path,std::ios::binary);
                return std::string(std::istreambuf_iterator<char>(file),{});
            };
            auto graphWithFunctions=northstarcpp::compile_material_graph_with_functions(
                R"({"nodes":[
                    {"id":"c","op":"parameter","parameter":"base_color"},
                    {"id":"mix","op":"scalar","value":0.4},
                    {"id":"f","op":"function",
                     "path":"MaterialFunctions/SoftTint.material-function.json",
                     "output":"result","inputs":{"color":"c","mix":"mix"}}
                ],"outputs":{"base_color":"f"}})",resolver);
            auto shaderWithFunctions=graphWithFunctions+
                northstarcpp::shaders::authored_material_shader;
            compile(shaderWithFunctions,"material_vs","vs_5_0");
            compile(shaderWithFunctions,"material_ps","ps_5_0");
            compile(shaderWithFunctions,"material_gbuffer_ps","ps_5_0");
        }
        std::cout<<"Typed Material Graph + nested Functions HLSL VS/PS/GBuffer: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"Typed Material Graph HLSL: FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
