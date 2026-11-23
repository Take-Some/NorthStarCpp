// Hardware PCF/PCSS A/B in the native D3D12 deferred provider.
// Compares identical caster/receiver geometry under controlled sun lighting.
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_capture_api.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_timing_api.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <algorithm>
#define ENSURE(x) do {if(!(x))throw std::runtime_error(#x);}while(false)
namespace {
struct Frame {
    std::vector<std::uint8_t> rgba;
    std::uint32_t width=0,height=0;
    std::vector<double> gpu_total_samples;
    std::vector<double> gpu_deferred_samples;
};
Frame sample(HMODULE dll,HWND hwnd,bool pcss,bool shadows=true,
             const char* diagnostic=nullptr,bool compact_normal=false) {
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_DEBUG",diagnostic));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_VERSION","2"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_NORMAL_SNORM8",compact_normal?"1":"0"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_SHADOWS",shadows?"1":"0"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_PCSS",pcss?"1":"0"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG","5"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS","20"));
    ENSURE(SetEnvironmentVariableA("NORTHSTARCPP_PCSS_QUALITY","3"));
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(dll,"northstar_module_query"));
    ENSURE(query);
    auto* module=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_ABI);
    auto* cap=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_CAPTURE_MODULE_ABI);
    auto* mat=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_MATERIALS_MODULE_ABI);
    auto* timing_module=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_TIMING_MODULE_ABI);
    auto* timing=timing_module?
        static_cast<NorthStarRenderTimingApi const*>(timing_module->api):nullptr;
    ENSURE(module&&cap&&mat);
    auto* render=static_cast<NorthStarRenderApi const*>(module->api);
    auto* capture=static_cast<NorthStarRenderCaptureApi const*>(cap->api);
    auto* materials=static_cast<NorthStarRenderMaterialsApi const*>(mat->api);
    ENSURE(render&&capture&&materials&&materials->set_batches&&render->create&&capture->request&&capture->read);
    void* state=render->create(hwnd,0);
    if(!state)throw std::runtime_error(module->last_error());
    try {
        // The ground must use a lit PBR material. Debug cubes explicitly
        // have negative GBuffer roughness and bypass all shadows.
        std::array<NorthStarMaterialVertex,6> plane{{
            {-6.f,.03f,1.f,0.f,1.f,0.f,0.f,0.f},
            {-6.f,.03f,13.f,0.f,1.f,0.f,0.f,1.f},
            { 6.f,.03f,13.f,0.f,1.f,0.f,1.f,1.f},
            {-6.f,.03f,1.f,0.f,1.f,0.f,0.f,0.f},
            { 6.f,.03f,13.f,0.f,1.f,0.f,1.f,1.f},
            { 6.f,.03f,1.f,0.f,1.f,0.f,1.f,0.f}
        }};
        NorthStarMaterialBatch receiver{};
        receiver.vertices=plane.data();
        receiver.vertex_count=std::uint32_t(plane.size());
        receiver.base_color[0]=.84f;receiver.base_color[1]=.18f;
        receiver.base_color[2]=.18f;receiver.base_color[3]=1.f;
        receiver.roughness=.85f;receiver.unlit=0;
        ENSURE(materials->set_batches(state,&receiver,1));
        std::array<NorthStarRenderCube,1> cubes{};
        cubes[0].x=1.f;cubes[0].y=1.1f;cubes[0].z=7.f;
        cubes[0].size=2.25f;cubes[0].rgb=0x55ed77u;
        cubes[0].rotation[0]=cubes[0].rotation[4]=cubes[0].rotation[8]=1.f;
        NorthStarRenderFrame frame{};
        frame.cubes=cubes.data();frame.count=1;frame.selected=-1;
        frame.camera_override=1;frame.camera_y=11.f;frame.camera_pitch=-.95f;
        frame.camera_fov_y_degrees=68.f;
        frame.camera_near_clip=.1f;frame.camera_far_clip=90.f;
        ENSURE(render->draw(state,&frame));
        ENSURE(capture->request(state));
        ENSURE(render->draw(state,&frame));
        ENSURE(render->draw(state,&frame));
        Frame result{};
        ENSURE(capture->read(state,nullptr,0,&result.width,&result.height));
        ENSURE(result.width>128&&result.height>128 &&
               std::uint64_t(result.width)*result.height<=4'000'000);
        result.rgba.resize(std::size_t(result.width)*result.height*4);
        ENSURE(capture->read(state,result.rgba.data(),
            static_cast<std::uint32_t>(result.rgba.size()),
            &result.width,&result.height));
        // Measure an identical PBR lit receiver for PCF and PCSS.
        // The timing read explicitly synchronizes the GPU; only used by QA.
        if(!diagnostic && shadows && !compact_normal && timing&&timing->read) {
            for(int i=0;i<24;++i) {
                ENSURE(render->draw(state,&frame));
                NorthStarRenderTimingStats measured{};
                if(timing->read(state,&measured) && measured.valid && i>=4) {
                    result.gpu_total_samples.push_back(measured.total_gpu_ms);
                    result.gpu_deferred_samples.push_back(measured.deferred_gpu_ms);
                }
            }
        }
        render->destroy(state);
        return result;
    }catch(...) {render->destroy(state);throw;}
}
void write_ppm(std::filesystem::path path,Frame const& image) {
    std::ofstream stream(path,std::ios::binary);
    ENSURE(stream.good());
    stream<<"P6\n"<<image.width<<" "<<image.height<<"\n255\n";
    for(std::size_t i=0;i<image.rgba.size();i+=4)
        stream.write(reinterpret_cast<char const*>(image.rgba.data()+i),3);
}
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    wchar_t const* cls=L"NorthStarD3D12PCSSAB";
    HMODULE dll=nullptr;HWND hwnd=nullptr;bool registered=false;
    HINSTANCE instance=GetModuleHandleW(nullptr);
    auto cleanup=[&]{
        if(hwnd)DestroyWindow(hwnd);
        if(registered)UnregisterClassW(cls,instance);
        if(dll)FreeLibrary(dll);
    };
    try {
        WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=instance;wc.lpszClassName=cls;
        ENSURE(RegisterClassW(&wc));registered=true;
        hwnd=CreateWindowW(cls,L"NorthStar D3D12 PCSS A/B GPU",
            WS_OVERLAPPEDWINDOW,16,16,800,600,nullptr,nullptr,instance,nullptr);
        ENSURE(hwnd);ShowWindow(hwnd,SW_SHOW);
        dll=LoadLibraryW(std::filesystem::u8path(argv[1]).wstring().c_str());
        ENSURE(dll);
        Frame diag=sample(dll,hwnd,false,true,"shadow");
        Frame depth=sample(dll,hwnd,false,true,"shadow_depth");
        Frame tile_debug=sample(dll,hwnd,false,true,"tile_lights");
        Frame cascade_debug=sample(dll,hwnd,false,true,"csm_cascades");
        Frame absent=sample(dll,hwnd,false,false);
        Frame pcf=sample(dll,hwnd,false);
        Frame compact=sample(dll,hwnd,false,true,nullptr,true);
        Frame pcss=sample(dll,hwnd,true);
        ENSURE(pcf.width==pcss.width&&pcf.height==pcss.height);
        auto root=std::filesystem::u8path(argv[1]).parent_path();
        write_ppm(root/"d3d12_shadow_none.ppm",absent);
        write_ppm(root/"d3d12_shadow_visibility.ppm",diag);
        write_ppm(root/"d3d12_shadow_depth.ppm",depth);
        write_ppm(root/"d3d12_gbuffer_tile_lights.ppm",tile_debug);
        write_ppm(root/"d3d12_gbuffer_cascade_index.ppm",cascade_debug);
        write_ppm(root/"d3d12_shadow_pcf.ppm",pcf);
        write_ppm(root/"d3d12_gbuffer_normal_snorm8.ppm",compact);
        write_ppm(root/"d3d12_shadow_pcss.ppm",pcss);
        unsigned changed=0,receiver=0,cast_changed=0;
        for(std::size_t i=0;i<pcf.rgba.size();i+=4) {
            // The red ground receiver excludes the green elevated caster.
            int r=pcf.rgba[i],g=pcf.rgba[i+1],b=pcf.rgba[i+2];
            if(r<35 || r<int(g*1.15f) || r<int(b*1.15f))continue;
            ++receiver;
            if(std::abs(int(absent.rgba[i])-int(pcf.rgba[i]))>4)++cast_changed;
            if(std::abs(int(pcf.rgba[i])-int(pcss.rgba[i]))>4)++changed;
        }
        auto count_non_white=[&](Frame const& f) {
            unsigned count=0;
            for(std::size_t i=0;i<f.rgba.size();i+=4)
                if(f.rgba[i]<245 && f.rgba[i+1]<245 && f.rgba[i+2]<245)
                    ++count;
            return count;
        };
        std::printf("D3D12 PCSS diag: shadow_visibility_nonwhite=%u, "
                    "depth_nonwhite=%u\n",
                    count_non_white(diag),count_non_white(depth));
        std::printf("D3D12 PCSS A/B: pixels=%u, receiver=%u, "
                    "pcss_vs_pcf=%u, csm_vs_none=%u\n",pcf.width*pcf.height,receiver,changed,cast_changed);
        ENSURE(pcf.width==compact.width&&pcf.height==compact.height);
        std::uint64_t difference=0;
        unsigned compared_channels=0;
        for(std::size_t i=0;i<pcf.rgba.size();i+=4) {
            if(pcf.rgba[i]<40 || pcf.rgba[i]<pcf.rgba[i+1]*1.15f)
                continue;
            for(unsigned channel=0;channel<3;++channel) {
                difference+=std::abs(int(pcf.rgba[i+channel])-
                                      int(compact.rgba[i+channel]));
                ++compared_channels;
            }
        }
        double mean_error=compared_channels?
            double(difference)/double(compared_channels):0.;
        std::printf("D3D12 16F vs 8SNORM: receiver mean RGB error=%.3f/255 "
                    "compared_channels=%u\n",mean_error,compared_channels);
        ENSURE(compared_channels>1000 && mean_error<15.);
        auto percentiles=[](std::vector<double> v) {
            if(v.empty())return std::array<double,2>{0.,0.};
            std::sort(v.begin(),v.end());
            return std::array<double,2>{v[v.size()/2],
                v[std::min(v.size()-1,
                    std::size_t(.95*double(v.size()-1)))]};
        };
        auto c=percentiles(pcf.gpu_total_samples);
        auto s=percentiles(pcss.gpu_total_samples);
        auto cd=percentiles(pcf.gpu_deferred_samples);
        auto sd=percentiles(pcss.gpu_deferred_samples);
        std::printf("D3D12 lit PBR GPU timing: PCF samples=%zu "
                    "total_p50=%.4f total_p95=%.4f deferred_p50=%.4f "
                    "deferred_p95=%.4f; PCSS samples=%zu total_p50=%.4f "
                    "total_p95=%.4f deferred_p50=%.4f deferred_p95=%.4f ms\n",
                    pcf.gpu_total_samples.size(),c[0],c[1],cd[0],cd[1],
                    pcss.gpu_total_samples.size(),s[0],s[1],sd[0],sd[1]);
        unsigned diagnostic_delta=0;
        for(std::size_t i=0;i<pcf.rgba.size();i+=4) {
            diagnostic_delta+=
                std::abs(int(pcf.rgba[i])-int(tile_debug.rgba[i]))>10;
            diagnostic_delta+=
                std::abs(int(pcf.rgba[i])-int(cascade_debug.rgba[i]))>10;
        }
        std::printf("D3D12 GBuffer debug A/B: changed=%u\n",diagnostic_delta);
        ENSURE(diagnostic_delta>2000);
        ENSURE(receiver>1000);
        ENSURE(changed>50);
        cleanup();return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"D3D12 PCSS GPU test failed: %s\n",e.what());
        cleanup();return 1;
    }
}
