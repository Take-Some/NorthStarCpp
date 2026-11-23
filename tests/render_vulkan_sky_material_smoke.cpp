// Regression: the sharedAssets sky atmosphere is compiled as a dynamic
// NS_GPU_SKY Material Graph and displayed through the real GPU. The Vulkan
// material UBO must match NorthStarGpuSkyUniforms + CloudLayers at binding 6.
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_sky_api.h>
#include <northstarcpp/render_capture_api.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <filesystem>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>
#define REQUIRE(x) do {if(!(x))throw std::runtime_error(#x);}while(false)
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    const wchar_t* cls=L"NorthStarSkyMaterialRegression";
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=cls;
    HMODULE dll=nullptr;
    HWND hwnd=nullptr;
    void* engine=nullptr;
    const NorthStarRenderApi* renderer=nullptr;
    bool registered=false;
    auto cleanup=[&] {
        if(engine && renderer)renderer->destroy(engine);
        if(hwnd)DestroyWindow(hwnd);
        if(registered)UnregisterClassW(cls,wc.hInstance);
        if(dll)FreeLibrary(dll);
    };
    try {
        REQUIRE(RegisterClassW(&wc));registered=true;
        hwnd=CreateWindowW(cls,L"NorthStar Sky material test",
            WS_OVERLAPPEDWINDOW,20,20,640,480,nullptr,nullptr,
            wc.hInstance,nullptr);
        REQUIRE(hwnd);
        ShowWindow(hwnd,SW_SHOW);
        dll=LoadLibraryW(std::filesystem::u8path(argv[1]).wstring().c_str());
        REQUIRE(dll);
        auto query=reinterpret_cast<NorthStarModuleQuery>(
            GetProcAddress(dll,"northstar_module_query"));
        REQUIRE(query);
        auto* base=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_ABI);
        auto* smod=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_SKY_MODULE_ABI);
        auto* cmod=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_CAPTURE_MODULE_ABI);
        REQUIRE(base&&smod&&cmod);
        renderer=static_cast<NorthStarRenderApi const*>(base->api);
        auto* sky=static_cast<NorthStarRenderSkyApi const*>(smod->api);
        auto* capture=static_cast<NorthStarRenderCaptureApi const*>(cmod->api);
        REQUIRE(renderer&&sky&&sky->set_uniforms&&capture&&capture->request&&capture->read);
        engine=renderer->create(hwnd,0);
        if(!engine)throw std::runtime_error(std::string("Vulkan: ")+base->last_error());
        NorthStarGpuSkyUniforms weather{};
        weather.flags[0]=1.f;weather.flags[1]=1.f;
        weather.sun_direction[0]=.45f;
        weather.sun_direction[1]=.82f;
        weather.sun_direction[2]=.35f;
        weather.atmosphere[0]=1.f;
        weather.atmosphere[1]=.22f;
        weather.atmosphere[2]=1.f;
        weather.camera_world[1]=5.f;
        REQUIRE(sky->set_uniforms(engine,&weather));
        std::array<NorthStarSkyVertex,3> verts{{
            {-1.f,0.f,3.f,0.f,0.f},
            {1.f,0.f,3.f,1.f,0.f},
            {0.f,1.f,3.f,.5f,1.f}
        }};
        std::array<std::uint32_t,3> indices{{0,1,2}};
        std::array<std::uint8_t,16> rgba{{
            127,127,127,255, 180,180,180,255,
            110,110,110,255, 255,255,255,255
        }};
        NorthStarSky dome{};
        dome.vertices=verts.data();dome.vertex_count=3;
        dome.indices=indices.data();dome.index_count=3;
        dome.rgba8=rgba.data();dome.width=2;dome.height=2;
        dome.tint_r=dome.tint_g=dome.tint_b=1.f;
        REQUIRE(renderer->set_sky(engine,&dome));
        NorthStarRenderFrame frame{};
        frame.camera_fov_y_degrees=70.f;
        frame.camera_near_clip=.1f;
        frame.camera_far_clip=250.f;
        // A dynamic NS_GPU_SKY graph compilation occurs on this first draw.
        // The previous bug produced 'gpu_sky: undeclared identifier' here.
        REQUIRE(renderer->draw(engine,&frame));
        REQUIRE(capture->request(engine));
        REQUIRE(renderer->draw(engine,&frame));
        REQUIRE(renderer->draw(engine,&frame));
        std::uint32_t w=0,h=0;
        REQUIRE(capture->read(engine,nullptr,0,&w,&h));
        REQUIRE(w>=128&&h>=128);
        std::vector<std::uint8_t> pixels(std::size_t(w)*h*4);
        REQUIRE(capture->read(engine,pixels.data(),
            static_cast<std::uint32_t>(pixels.size()),&w,&h));
        unsigned bright=0;
        for(std::size_t i=0;i<pixels.size();i+=4)
            bright+=(pixels[i]>25||pixels[i+1]>25||pixels[i+2]>25);
        std::printf("Vulkan NS_GPU_SKY dynamic Material Graph: %ux%u "
                    "bright pixels=%u\n",w,h,bright);
        REQUIRE(bright>1000);
        REQUIRE(renderer->set_sky(engine,nullptr));
        REQUIRE(renderer->draw(engine,&frame));
        cleanup();
        return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"Vulkan Sky Material Graph failure: %s\n",e.what());
        cleanup();
        return 1;
    }
}
