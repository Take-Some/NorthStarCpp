// Validate native texture-array layered GBuffer HLSL on D3DCompiler.
#include "../../engine/northstarcpp/modules/render/shared/materials/material_hlsl.hpp"
#include <windows.h>
#include <d3dcompiler.h>
#include <string>
#include <iostream>
static bool check(std::string source,const char* entry,const char* profile) {
    ID3DBlob* bytecode=nullptr;
    ID3DBlob* errors=nullptr;
    auto status=D3DCompile(source.data(),source.size(),"native_multilayer",
        nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,
        &bytecode,&errors);
    if(errors) {
        if(FAILED(status))std::cerr<<std::string((char*)errors->GetBufferPointer(),
                            errors->GetBufferSize())<<"\n";
        errors->Release();
    }
    if(bytecode)bytecode->Release();
    return SUCCEEDED(status);
}
int main() {
    std::string shader=northstarcpp::shaders::authored_material_shader;
    if(!check(shader,"material_vs","vs_5_0") ||
       !check(shader,"material_gbuffer_ps","ps_5_0"))return 1;
    shader="#define NS_GPU_RIGID_INSTANCED 1\n#define NS_GPU_LAYERED 1\n"+shader;
    if(!check(shader,"material_instanced_vs","vs_5_0") ||
       !check(shader,"material_gbuffer_ps","ps_5_0"))return 2;
    shader="#define NS_GBUFFER_V2 1\n"+shader;
    if(!check(shader,"material_gbuffer_ps","ps_5_0"))return 3;
    return 0;
}
