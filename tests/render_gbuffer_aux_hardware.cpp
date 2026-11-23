// Hardware MRT4 material AO/clearcoat/sheen acceptance for Vulkan and D3D12.
// Tests *actual* PBR GPU readbacks, not source text or shader compilation alone.
// Usage: render_gbuffer_aux_hardware.exe <render_vulkan.dll|render_d3d12.dll>
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_capture_api.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#define REQUIRE(x) do {if(!(x))throw std::runtime_error(#x);}while(false)
namespace {
struct Capture {
    std::vector<std::uint8_t> rgba;
    std::uint32_t w=0,h=0;
};
Capture run(HMODULE dll,HWND hwnd,char const* mode,bool authored) {
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_DEBUG",mode));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_VERSION","2"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_NORMAL_SNORM8","0"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_DEFERRED","1"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","1"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_CSM","0"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_SHADOWS","0"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HIZ","0"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HIZ_CULL","0"));
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(dll,"northstar_module_query"));
    REQUIRE(query);
    auto* standard=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
                          NORTHSTARCPP_RENDER_ABI);
    auto* material=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
                          NORTHSTARCPP_RENDER_MATERIALS_MODULE_ABI);
    auto* v2=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
                          NORTHSTARCPP_RENDER_MATERIALS_V2_MODULE_ABI);
    auto* gpu=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
                     NORTHSTARCPP_RENDER_CAPTURE_MODULE_ABI);
    REQUIRE(standard&&material&&v2&&gpu);
    auto* renderer=static_cast<NorthStarRenderApi const*>(standard->api);
    auto* mats=static_cast<NorthStarRenderMaterialsApi const*>(material->api);
    auto* graph=static_cast<NorthStarRenderMaterialsApiV2 const*>(v2->api);
    auto* capture=static_cast<NorthStarRenderCaptureApi const*>(gpu->api);
    void* state=renderer->create(hwnd,0);
    if(!state)throw std::runtime_error(standard->last_error());
    try {
        std::array<NorthStarMaterialVertex,6> surface{{
            {-2.f,-2.f,5.f,0.f,0.f,-1.f,0.f,1.f},
            {-2.f, 2.f,5.f,0.f,0.f,-1.f,0.f,0.f},
            { 2.f, 2.f,5.f,0.f,0.f,-1.f,1.f,0.f},
            {-2.f,-2.f,5.f,0.f,0.f,-1.f,0.f,1.f},
            { 2.f, 2.f,5.f,0.f,0.f,-1.f,1.f,0.f},
            { 2.f,-2.f,5.f,0.f,0.f,-1.f,1.f,1.f}
        }};
        NorthStarMaterialBatch plain{};
        plain.vertices=surface.data();plain.vertex_count=6;
        plain.base_color[0]=plain.base_color[1]=plain.base_color[2]=1.f;
        plain.base_color[3]=1.f;
        plain.roughness=.78f;plain.metallic=.08f;plain.unlit=0u;
        // Material Graph cross-API DSL, expanded to HLSL by D3D12 and
        // converted to GLSL by Vulkan's shaderc graph compiler.
        static constexpr char authored_graph[]=
            "#define NS_GRAPH_AO(p) (float4(0.32,0.32,0.32,0.32))\n"
            "#define NS_GRAPH_CLEARCOAT(p) (float4(0.65,0.65,0.65,0.65))\n"
            "#define NS_GRAPH_SHEEN(p) (float4(0.24,0.24,0.24,0.24))\n";
        if(authored) {
            NorthStarMaterialBatchV2 typed{};
            typed.material=plain;
            typed.blend_mode=0u;
            typed.opacity=1.f;
            typed.alpha_cutoff=.5f;
            typed.graph_hlsl_defines=authored_graph;
            typed.graph_hlsl_bytes=sizeof(authored_graph)-1;
            REQUIRE(graph->set_batches_v2(state,&typed,1));
        }else {
            REQUIRE(mats->set_batches(state,&plain,1));
        }
        NorthStarRenderFrame frame{};
        frame.camera_override=1;
        frame.camera_x=frame.camera_y=frame.camera_z=0.f;
        frame.camera_near_clip=.1f;frame.camera_far_clip=70.f;
        frame.camera_fov_y_degrees=70.f;frame.selected=-1;
        for(int i=0;i<18;++i) {
            if(!renderer->draw(state,&frame))
                throw std::runtime_error(std::string("draw failed: ")+
                                         standard->last_error());
            if(i<8)std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        REQUIRE(capture->request(state));
        REQUIRE(renderer->draw(state,&frame));
        REQUIRE(renderer->draw(state,&frame));
        Capture result{};
        REQUIRE(capture->read(state,nullptr,0,&result.w,&result.h));
        REQUIRE(result.w>=128 && result.h>=128);
        result.rgba.resize(std::size_t(result.w)*result.h*4u);
        REQUIRE(capture->read(state,result.rgba.data(),
                             std::uint32_t(result.rgba.size()),
                             &result.w,&result.h));
        renderer->destroy(state);
        return result;
    }catch(...){renderer->destroy(state);throw;}
}
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    HMODULE dll=nullptr;HWND window=nullptr;bool registered=false;
    wchar_t const* cls=L"NorthStarGBufferAuxHardware";
    HINSTANCE instance=GetModuleHandleW(nullptr);
    auto cleanup=[&]{
        if(window)DestroyWindow(window);
        if(registered)UnregisterClassW(cls,instance);
        if(dll)FreeLibrary(dll);
    };
    try{
        WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=instance;wc.lpszClassName=cls;
        REQUIRE(RegisterClassW(&wc));registered=true;
        window=CreateWindowW(cls,L"NorthStar GBuffer V2 MRT4 GPU",
            WS_OVERLAPPEDWINDOW,8,8,752,480,
            nullptr,nullptr,instance,nullptr);
        REQUIRE(window);ShowWindow(window,SW_SHOW);
        dll=LoadLibraryW(std::filesystem::u8path(argv[1]).wstring().c_str());
        REQUIRE(dll);
        for(auto const* mode:{"material_ao","clearcoat","sheen"}) {
            Capture normal=run(dll,window,mode,false);
            Capture authored=run(dll,window,mode,true);
            REQUIRE(normal.w==authored.w&&normal.h==authored.h);
            unsigned changed=0;
            std::uint64_t abs_error=0;
            for(std::size_t i=0;i<normal.rgba.size();i+=4) {
                int const delta=std::abs(int(normal.rgba[i])-
                                         int(authored.rgba[i]));
                if(delta>9)++changed;
                abs_error+=std::uint64_t(delta);
            }
            std::printf("GBuffer MRT4 %s: changed=%u/%u abs_diff=%llu\n",
                        mode,changed,normal.w*normal.h,
                        static_cast<unsigned long long>(abs_error));
            REQUIRE(changed>1000);
        }
        cleanup();return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"GBuffer V2 GPU Material Graph failure: %s\n",
                     e.what());
        cleanup();return 1;
    }
}
