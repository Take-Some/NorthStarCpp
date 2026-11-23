// Native D3D11 shader compilation isolated from renderer state and D3D11 Com<T>.
#include "shader_compiler.hpp"
#include "../shared/generated/renderer_inline_shaders.hpp"
#include "../shared/materials/material_hlsl.hpp"
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include <stdexcept>
namespace northstarcpp::render::d3d11::shader_compiler {
using northstarcpp::shaders::authored_material_shader;
namespace {
void check(HRESULT result,const char* action) {
    if(FAILED(result)) {
        char code[24]{};
        std::snprintf(code,sizeof(code)," (0x%08lx)",static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(action)+code);
    }
}
}
constexpr auto& shader_code=northstarcpp::shaders::d3d11_primitive_hlsl;

// Dedicated authored-object material pipeline: real mesh UVs and normals,
// GGX microfacet lighting, Base Color/Normal/Roughness/Metallic/Emissive maps.
constexpr auto& sky_shader_code=northstarcpp::shaders::d3d11_sky_hlsl;

constexpr auto& character_shader_code=northstarcpp::shaders::d3d11_character_hlsl;
void compile_character(char const* entry,char const* profile,ID3DBlob** output)
{
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    auto const status = D3DCompile(character_shader_code,sizeof(character_shader_code)-1,
        "character",nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,
        output,errors.GetAddressOf());
    if (FAILED(status) && errors.Get())
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(status,"Compile character shader");
}

void compile_authored_material(const char* entry,const char* profile,ID3DBlob** result) {
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    std::string const program=std::string("#define NS_D3D11_DYNAMIC_LIGHTS 1\n")+
        authored_material_shader;
    auto const status=D3DCompile(program.data(),
        program.size(),"NorthStar Material PBR",
        nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,
        result,errors.GetAddressOf());
    if(FAILED(status) && errors.Get())
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(status,"Compile authored material shader");
}
void compile_sky(char const* entry, char const* profile, ID3DBlob** output)
{
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    auto const hr = D3DCompile(sky_shader_code, sizeof(sky_shader_code)-1,
        "skydome", nullptr, nullptr, entry, profile, D3DCOMPILE_ENABLE_STRICTNESS,
        0, output, errors.GetAddressOf());
    if (FAILED(hr) && errors.Get())
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(hr, "Compile skydome shader");
}

void compile(char const* entry, char const* profile, ID3DBlob** output)
{
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    auto const hr = D3DCompile(shader_code, sizeof(shader_code) - 1, "viewport", nullptr,
        nullptr, entry, profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, output, errors.GetAddressOf());
    if (FAILED(hr) && errors.Get())
        throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(hr, "Compile viewport shader");
}

} // namespace northstarcpp::render::d3d11::shader_compiler
