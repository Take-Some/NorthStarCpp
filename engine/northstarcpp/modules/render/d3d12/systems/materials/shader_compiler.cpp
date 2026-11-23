// Native D3D12 shader compilation, isolated from Renderer GPU state.
#include "shader_compiler.hpp"
#include "../shared/generated/renderer_inline_shaders.hpp"
#include "../shared/materials/material_hlsl.hpp"
#include "../shared/deferred/deferred_hlsl.hpp"
#include "../shared/temporal/motion_hlsl.hpp"
#include "../shared/postfx/postfx_hlsl.hpp"
#include "../shared/postfx/postfx_bloom_hlsl.hpp"
#include "../shared/postfx/postfx_hdr_hlsl.hpp"
#include "../shared/shadows/shadow_hlsl.hpp"
#include "../shared/editor/editor_grid_hlsl.hpp"
#include "../shared/sky/engine_sky_generated.hpp"
#include <cstdio>
#include <cstring>
#include <stdexcept>
namespace northstarcpp::render::d3d12::shader_compiler {
using Microsoft::WRL::ComPtr;
using northstarcpp::shaders::authored_material_shader;
using northstarcpp::shaders::deferred_light_shader;
using northstarcpp::shaders::camera_motion_shader;
using northstarcpp::shaders::scene_fxaa_shader;
using northstarcpp::shaders::scene_bloom_shader;
using northstarcpp::shaders::scene_hdr_shader;
using northstarcpp::shaders::directional_shadow_shader;
namespace {
void check(HRESULT result,const char* action) {
    if(FAILED(result)) {
        char code[24]{};
        std::snprintf(code,sizeof(code)," (0x%08lx)",static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(action)+code);
    }
}
}
ComPtr<ID3DBlob> compile(const char* entry) {
    static constexpr auto& code=northstarcpp::shaders::d3d12_primitive_hlsl;
    ComPtr<ID3DBlob> binary,errors;
    bool const extended=std::strcmp(entry,"ps_gbuffer_v2")==0;
    D3D_SHADER_MACRO definitions[2]{{"NS_GBUFFER_V2","1"},{nullptr,nullptr}};
    auto hr=D3DCompile(code,sizeof(code)-1,"NorthStar D3D12",
        extended?definitions:nullptr,nullptr,
        extended?"ps_gbuffer":entry,entry[0]=='v'?"vs_5_0":"ps_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS,0,&binary,&errors);
    if(FAILED(hr)&&errors)
        throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    check(hr,"Compile D3D12 shader");return binary;
}
ComPtr<ID3DBlob> compile_editor_grid(char const* entry,char const* profile) {
    auto const& source=northstarcpp::shaders::analytic_editor_grid_hlsl;
    ComPtr<ID3DBlob> binary,errors;
    auto const hr=D3DCompile(source,sizeof(source)-1,"NorthStar D3D12 grid",
        nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,
        &binary,&errors);
    if(FAILED(hr)&&errors)
        throw std::runtime_error(
            static_cast<const char*>(errors->GetBufferPointer()));
    check(hr,"Compile D3D12 analytic editor grid");
    return binary;
}
// Engine Sky is the generated copy of sharedAssets/shaders/sky/atmosphere.hlsl.


ComPtr<ID3DBlob> compile_sky(const char* entry,const char* profile) {
    ComPtr<ID3DBlob> compiled,errors;
    HRESULT result=D3DCompile(northstarcpp::shaders::sky_atmosphere_hlsl,
        sizeof(northstarcpp::shaders::sky_atmosphere_hlsl)-1,
        "NorthStar D3D12 sky",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&compiled,&errors);
    if(FAILED(result)&&errors)
        throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    check(result,"Compile D3D12 sky");
    return compiled;
}
ComPtr<ID3DBlob> compile_authored_material(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> compiled,errors;
    HRESULT result=D3DCompile(authored_material_shader,sizeof(authored_material_shader)-1,
        "NorthStar D3D12 Material PBR",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&compiled,&errors);
    if(FAILED(result) && errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(result,"Compile D3D12 authored PBR shader");
    return compiled;
}
ComPtr<ID3DBlob> compile_material_variant(
    std::string const& source,char const* entry,char const* profile)
{
    ComPtr<ID3DBlob> binary,errors;
    HRESULT const status=D3DCompile(source.data(),source.size(),
        "NorthStar D3D12 Material Graph",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&binary,&errors);
    if(FAILED(status)&&errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(status,"Compile D3D12 material graph variant");
    return binary;
}
ComPtr<ID3DBlob> compile_deferred(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> compiled,errors;
    HRESULT result=D3DCompile(deferred_light_shader,sizeof(deferred_light_shader)-1,
        "NorthStar deferred lighting",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&compiled,&errors);
    if(FAILED(result)&&errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(result,"Compile D3D12 deferred lighting shader");
    return compiled;
}
ComPtr<ID3DBlob> compile_motion(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> binary,errors;
    auto hr=D3DCompile(camera_motion_shader,sizeof(camera_motion_shader)-1,
        "NorthStar D3D12 camera velocity",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&binary,&errors);
    if(FAILED(hr)&&errors)
        throw std::runtime_error(
            static_cast<const char*>(errors->GetBufferPointer()));
    check(hr,"Compile D3D12 velocity shader");
    return binary;
}
ComPtr<ID3DBlob> compile_fxaa(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> compiled,errors;
    HRESULT result=D3DCompile(scene_fxaa_shader,sizeof(scene_fxaa_shader)-1,
        "NorthStar FXAA post processing",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&compiled,&errors);
    if(FAILED(result)&&errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(result,"Compile D3D12 FXAA shader");
    return compiled;
}
ComPtr<ID3DBlob> compile_bloom(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> binary,errors;
    HRESULT result=D3DCompile(scene_bloom_shader,sizeof(scene_bloom_shader)-1,
        "NorthStar quarter-res bloom",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&binary,&errors);
    if(FAILED(result)&&errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(result,"Compile D3D12 bloom shader");return binary;
}
ComPtr<ID3DBlob> compile_hdr(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> binary,errors;
    std::string source(scene_hdr_shader);
    auto const at=source.find("float4 hdr_tonemap_ps(");
    if(at==std::string::npos)
        throw std::logic_error("Missing built-in NorthStar HDR entrypoint");
    source.insert(at,northstarcpp::shaders::sky_sun_optics_hlsl);
    HRESULT hr=D3DCompile(source.data(),source.size(),
        "NorthStar HDR postprocessing",nullptr,nullptr,entry,profile,
        D3DCOMPILE_ENABLE_STRICTNESS,0,&binary,&errors);
    if(FAILED(hr)&&errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(hr,"Compile HDR postprocessing shader");return binary;
}
ComPtr<ID3DBlob> compile_shadow(char const* entry,char const* profile) {
    ComPtr<ID3DBlob> binary,errors;
    HRESULT hr=D3DCompile(directional_shadow_shader,
        sizeof(directional_shadow_shader)-1,"NorthStar shadow depth",
        nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,
        0,&binary,&errors);
    if(FAILED(hr)&&errors)
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(hr,"Compile D3D12 shadow VS");return binary;
}
} // namespace northstarcpp::render::d3d12::shader_compiler
