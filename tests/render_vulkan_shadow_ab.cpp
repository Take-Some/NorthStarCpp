// Real-GPU Vulkan CSM A/B image acceptance: identical geometry/camera/BCn,
// separate provider instances toggled by NORTHSTARCPP_ENABLE_VULKAN_CSM.
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_surfaces_api.h>
#include <northstarcpp/render_capture_api.h>
#include <northstarcpp/render_sky_api.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <cstdint>
#define ENSURE(x) do {if(!(x))throw std::runtime_error(#x);} while(false)
namespace {
using Bytes=std::vector<std::uint8_t>;
struct FrameImage {
    Bytes rgba;
    unsigned w=0,h=0;
};
void save_ppm(std::filesystem::path p,FrameImage const& image) {
    std::ofstream f(p,std::ios::binary);
    if(!f)throw std::runtime_error("Cannot save Vulkan shadow GPU QA capture");
    f<<"P6\n"<<image.w<<" "<<image.h<<"\n255\n";
    for(std::size_t i=0;i<image.rgba.size();i+=4)
        f.write(reinterpret_cast<char const*>(image.rgba.data()+i),3);
}
FrameImage capture_one(HMODULE dll,HWND hwnd,bool csm,bool secondSun,
                       bool pcss=true) {
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_CSM",
                                    csm?"1":"0"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_PCSS",pcss?"1":"0"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG","4"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS","20"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_PCSS_QUALITY","3"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_DEFERRED","1"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","0"));
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(dll,"northstar_module_query"));
    ENSURE(query);
    auto* m=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
                  NORTHSTARCPP_RENDER_ABI);
    auto* surface_module=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_SURFACES_MODULE_ABI);
    auto* capture_module=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_CAPTURE_MODULE_ABI);
    auto* sky_module=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_SKY_MODULE_ABI);
    ENSURE(m&&surface_module&&capture_module&&sky_module);
    auto* render=static_cast<NorthStarRenderApi const*>(m->api);
    auto* surfaces=static_cast<NorthStarRenderSurfacesApi const*>(surface_module->api);
    auto* capture=static_cast<NorthStarRenderCaptureApi const*>(capture_module->api);
    auto* sky=static_cast<NorthStarRenderSkyApi const*>(sky_module->api);
    ENSURE(render&&surfaces&&capture&&sky&&sky->set_uniforms);
    auto* instance=render->create(hwnd,0);
    if(!instance)throw std::runtime_error(std::string("GPU creation: ")+m->last_error());
    auto release=[&]{render->destroy(instance);};
    try {
        // All nine native compressed texture slots must be resident before
        // enabling a World Surface. Distinct material colors expose receivers.
        NorthStarSurfaceMip mip{8,8,0,0};
        std::array<std::uint8_t,32> bc1{};
        std::array<std::uint8_t,64> bc5{};
        for(unsigned slot=0;slot<9;++slot) {
            auto const albedo=slot%3u==0u;
            mip.bytes=albedo?32u:64u;
            std::uint16_t color=slot<3?0xf800u:slot<6?0x07e0u:0x001fu;
            if(albedo)for(int block=0;block<4;++block) {
                bc1[block*8]=std::uint8_t(color&0xffu);
                bc1[block*8+1]=std::uint8_t(color>>8);
                bc1[block*8+2]=bc1[block*8];
                bc1[block*8+3]=bc1[block*8+1];
            }
            else for(int block=0;block<4;++block) {
                bc5[block*16]=bc5[block*16+1]=128;
                bc5[block*16+8]=bc5[block*16+9]=128;
            }
            NorthStarSurfaceTexture texture{};
            texture.slot=slot;texture.format_id=albedo?102:105;
            texture.srgb=albedo?1u:0u;
            texture.mip_count=1;texture.mips=&mip;
            texture.data=albedo?bc1.data():bc5.data();
            texture.data_bytes=mip.bytes;
            ENSURE(surfaces->set_texture(instance,&texture));
        }
        std::array<std::uint32_t,2> ids{1,2};
        ENSURE(surfaces->set_cube_surfaces(instance,ids.data(),2));
        NorthStarGpuSkyUniforms sky_values{};
        sky_values.flags[0]=1.f;sky_values.flags[1]=1.f;
        if(secondSun) {
            sky_values.sun_direction[0]=-.35f;
            sky_values.sun_direction[1]=.82f;
            sky_values.sun_direction[2]=.45f;
        }else {
            sky_values.sun_direction[0]=.45f;
            sky_values.sun_direction[1]=.82f;
            sky_values.sun_direction[2]=.35f;
        }
        sky_values.atmosphere[0]=1.f;
        sky_values.atmosphere[2]=1.f;
        ENSURE(sky->set_uniforms(instance,&sky_values));
        std::array<NorthStarRenderCube,2> cubes{};
        // The native cubes have uniform size. The first serves as a red
        // ground receiver (top y=0); the second is a green elevated caster.
        cubes[0].x=0.f;cubes[0].y=-5.f;cubes[0].z=7.f;
        cubes[0].size=10.f;cubes[0].rgb=0xffffffu;
        cubes[1].x=1.f;cubes[1].y=1.85f;cubes[1].z=8.f;
        cubes[1].size=2.25f;cubes[1].rgb=0xffffffu;
        for(auto& cube:cubes)
            cube.rotation[0]=cube.rotation[4]=cube.rotation[8]=1.f;
        NorthStarRenderFrame frame{};
        frame.cubes=cubes.data();frame.count=2;
        frame.selected=-1;
        frame.camera_y=3.0f;
        frame.camera_pitch=-.36f;
        frame.camera_fov_y_degrees=68.f;
        frame.camera_near_clip=.1f;frame.camera_far_clip=90.f;
        frame.verify_pixels=0;
        ENSURE(render->draw(instance,&frame));
        ENSURE(capture->request(instance));
        ENSURE(render->draw(instance,&frame));
        // Capture is resolved only after submission fence completion.
        ENSURE(render->draw(instance,&frame));
        std::uint32_t w=0,h=0;
        ENSURE(capture->read(instance,nullptr,0,&w,&h));
        ENSURE(w>=128&&h>=128&&std::uint64_t(w)*h<=4'000'000u);
        FrameImage output{};
        output.w=w;output.h=h;
        output.rgba.resize(std::size_t(w)*h*4u);
        ENSURE(capture->read(instance,output.rgba.data(),
             std::uint32_t(output.rgba.size()),&w,&h));
        release();
        return output;
    }catch(...) {
        release();
        throw;
    }
}
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    wchar_t const* cls=L"NorthStarVulkanShadowAB";
    HMODULE dll=nullptr;
    HWND window=nullptr;
    bool registered=false;
    auto cleanup=[&]{
        if(window)DestroyWindow(window);
        if(registered)UnregisterClassW(cls,GetModuleHandleW(nullptr));
        if(dll)FreeLibrary(dll);
    };
    try {
        WNDCLASSW wc{};
        wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=cls;
        ENSURE(RegisterClassW(&wc));
        registered=true;
        window=CreateWindowW(cls,L"NorthStar Vulkan shadow A/B GPU",
            WS_OVERLAPPEDWINDOW,10,10,800,600,
            nullptr,nullptr,wc.hInstance,nullptr);
        ENSURE(window);
        ShowWindow(window,SW_SHOW);
        dll=LoadLibraryW(std::filesystem::u8path(argv[1]).wstring().c_str());
        ENSURE(dll);
        auto no= capture_one(dll,window,false,false,false);
        auto pcf=capture_one(dll,window,true,false,false);
        auto yes=capture_one(dll,window,true,false,true);
        auto rotated=capture_one(dll,window,true,true,true);
        ENSURE(no.w==yes.w&&no.h==yes.h&&rotated.w==yes.w&&rotated.h==yes.h &&
               pcf.w==yes.w&&pcf.h==yes.h);
        auto const root=std::filesystem::u8path(argv[1]).parent_path();
        save_ppm(root/"vulkan_shadow_ab_off.ppm",no);
        save_ppm(root/"vulkan_shadow_ab_on.ppm",yes);
        save_ppm(root/"vulkan_shadow_pcf.ppm",pcf);
        save_ppm(root/"vulkan_shadow_pcss.ppm",yes);
        save_ppm(root/"vulkan_shadow_sun_rotated.ppm",rotated);
        unsigned comparable=0,shadowed=0,changed=0,shifted=0,pcss_changed=0;
        std::uint64_t weighted_difference=0;
        for(std::size_t i=0;i<no.rgba.size();i+=4) {
            int const r=no.rgba[i],g=no.rgba[i+1],b=no.rgba[i+2];
            int const delta=r-int(yes.rgba[i]);
            if(std::abs(delta)>10)++changed;
            // Only include red ground receiver pixels, exclude the green
            // foreground caster. Avoid counting environment/sky background.
            if(r<75 || r<int(g*1.4) || r<int(b*1.4))continue;
            ++comparable;
            if(std::abs(int(yes.rgba[i])-int(pcf.rgba[i]))>5)
                ++pcss_changed;
            if(std::abs(int(yes.rgba[i])-int(rotated.rgba[i]))>14)++shifted;
            if(delta>14) {
                ++shadowed;
                weighted_difference+=std::uint64_t(delta);
            }
        }
        std::printf("Vulkan forward shadow A/B GPU: pixels=%u, receiver=%u, "
                    "darkened=%u, changed=%u, sun_shift=%u, pcss_vs_pcf=%u, sum_darkening=%llu\n",
                    no.w*no.h,comparable,shadowed,changed,shifted,pcss_changed,
                    static_cast<unsigned long long>(weighted_difference));
        ENSURE(comparable>1000);
        ENSURE(shadowed>100);
        ENSURE(weighted_difference>5000);
        ENSURE(shifted>100);
        ENSURE(pcss_changed>100); // GPU penumbra must differ from fixed PCF
        cleanup();
        return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"Vulkan forward shadow A/B failure: %s\n",e.what());
        cleanup();return 1;
    }
}
