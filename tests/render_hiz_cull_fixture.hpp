#pragma once
// Hardware fixture shared by the D3D12 and Vulkan Hi-Z acceptance tests.
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_capture_api.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <vector>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <algorithm>
#define REQUIRE(x) do { if(!(x))throw std::runtime_error(#x); }while(false)
namespace northstarcpp::tests {
struct HiZBackend {
    char const* name;
    char const* filename_prefix;
    wchar_t const* window_class;
    char const* cull;
    char const* verify;
    char const* expect_culled;
    char const* enable_deferred;
    char const* enable_shadows;
};
struct Image {
    std::vector<std::uint8_t> rgba;
    std::uint32_t w=0,h=0;
};
struct FramePair {
    Image static_frame;
    Image moved_frame;
    Image edited_frame;
};
inline void save_ppm(std::filesystem::path target,Image const& image) {
    std::ofstream out(target,std::ios::binary);
    REQUIRE(out.good());
    out<<"P6\n"<<image.w<<" "<<image.h<<"\n255\n";
    for(std::size_t i=0;i<image.rgba.size();i+=4)
        out.write(reinterpret_cast<char const*>(image.rgba.data()+i),3);
}
inline FramePair capture(HMODULE dll,HWND hwnd,bool cull,HiZBackend const& backend) {
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HIZ","1"));
    REQUIRE(SetEnvironmentVariableA(backend.cull,
                                    cull?"1":"0"));
    REQUIRE(SetEnvironmentVariableA(backend.verify,
                                    cull?"1":"0"));
    REQUIRE(SetEnvironmentVariableA(backend.expect_culled,
                                    cull?"1":nullptr));
    REQUIRE(SetEnvironmentVariableA(backend.enable_deferred,"1"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","1"));
    REQUIRE(SetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_VERSION","2"));
    REQUIRE(SetEnvironmentVariableA(backend.enable_shadows,"0"));

    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(dll,"northstar_module_query"));
    REQUIRE(query);
    auto* base=query(NORTHSTARCPP_MODULE_ABI,
                     NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_ABI);
    auto* mats=query(NORTHSTARCPP_MODULE_ABI,
                     NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_MATERIALS_MODULE_ABI);
    auto* captures=query(NORTHSTARCPP_MODULE_ABI,
                     NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_CAPTURE_MODULE_ABI);
    REQUIRE(base&&mats&&captures);
    auto* renderer=static_cast<NorthStarRenderApi const*>(base->api);
    auto* materials=static_cast<NorthStarRenderMaterialsApi const*>(mats->api);
    auto* readback=static_cast<NorthStarRenderCaptureApi const*>(captures->api);
    REQUIRE(renderer&&materials&&materials->set_batches&&
            readback&&readback->request&&readback->read);
    void* state=renderer->create(hwnd,0);
    if(!state)throw std::runtime_error(base->last_error());
    try {
        // Both quads face the +Z camera. Far green batch is fully behind
        // near red opaque quad; candidate bounds sit strictly inside viewport.
        std::array<NorthStarMaterialVertex,6> near_quad{{
            {-2.8f,-2.8f,5.f,0.f,0.f,-1.f,0.f,1.f},
            {-2.8f, 2.8f,5.f,0.f,0.f,-1.f,0.f,0.f},
            { 2.8f, 2.8f,5.f,0.f,0.f,-1.f,1.f,0.f},
            {-2.8f,-2.8f,5.f,0.f,0.f,-1.f,0.f,1.f},
            { 2.8f, 2.8f,5.f,0.f,0.f,-1.f,1.f,0.f},
            { 2.8f,-2.8f,5.f,0.f,0.f,-1.f,1.f,1.f}
        }};
        std::array<NorthStarMaterialVertex,6> far_quad{{
            {-.9f,-.9f,8.f,0.f,0.f,-1.f,0.f,1.f},
            {-.9f, .9f,8.f,0.f,0.f,-1.f,0.f,0.f},
            { .9f, .9f,8.f,0.f,0.f,-1.f,1.f,0.f},
            {-.9f,-.9f,8.f,0.f,0.f,-1.f,0.f,1.f},
            { .9f, .9f,8.f,0.f,0.f,-1.f,1.f,0.f},
            { .9f,-.9f,8.f,0.f,0.f,-1.f,1.f,1.f}
        }};
        char growth[8]{};
        const bool test_growth=
            GetEnvironmentVariableA("NORTHSTARCPP_HIZ_TEST_GROWTH",
                                    growth,DWORD(sizeof(growth)))==1 &&
            growth[0]=='1';
        // 72 distinct draw commands exceed the first 64-candidate storage
        // allocation and must trigger GPU buffer growth to 128 entries.
        std::vector<NorthStarMaterialBatch> batches(test_growth?72u:2u);
        batches[0].vertices=near_quad.data();
        batches[0].vertex_count=std::uint32_t(near_quad.size());
        batches[0].base_color[0]=.90f;
        batches[0].base_color[1]=.16f;
        batches[0].base_color[2]=.16f;
        batches[0].base_color[3]=1.f;
        batches[0].roughness=.82f;
        batches[0].unlit=1u;
        batches[1].vertices=far_quad.data();
        batches[1].vertex_count=std::uint32_t(far_quad.size());
        batches[1].base_color[0]=.14f;
        batches[1].base_color[1]=.85f;
        batches[1].base_color[2]=.15f;
        batches[1].base_color[3]=1.f;
        batches[1].roughness=.82f;
        batches[1].unlit=1u;
        for(std::size_t i=2;i<batches.size();++i)
            batches[i]=batches[1]; // more fully occluded immutable batches
        REQUIRE(materials->set_batches(state,batches.data(),
                                       std::uint32_t(batches.size())));
        NorthStarRenderFrame frame{};
        frame.camera_x=0.f;frame.camera_y=0.f;frame.camera_z=0.f;
        frame.camera_override=1;
        frame.camera_fov_y_degrees=66.f;
        frame.camera_near_clip=.1f;frame.camera_far_clip=60.f;
        frame.selected=-1;
        frame.verify_pixels=0;
        // Frame1-2 populates and validates Hi-Z history; later frames
        // must use the GPU culler and 0-instance indirect commands.
        auto draw_checked=[&]{
            if(!renderer->draw(state,&frame))
                throw std::runtime_error(std::string(backend.name)+" renderer draw: "+
                                         base->last_error());
        };
        auto read_frame=[&] {
            REQUIRE(readback->request(state));
            draw_checked();
            draw_checked();
            Image result{};
            REQUIRE(readback->read(state,nullptr,0,&result.w,&result.h));
            REQUIRE(result.w>=128&&result.h>=128);
            result.rgba.resize(std::size_t(result.w)*result.h*4u);
            REQUIRE(readback->read(state,result.rgba.data(),
                     std::uint32_t(result.rgba.size()),&result.w,&result.h));
            return result;
        };
        for(int i=0;i<9;++i) {
            // The host can resubmit the same source every frame. Hi-Z must
            // still accumulate enough matching history to cull the back quad.
            REQUIRE(materials->set_batches(state,batches.data(),
                                           std::uint32_t(batches.size())));
            draw_checked();
        }
        auto image=read_frame();
        REQUIRE(SetEnvironmentVariableA(backend.expect_culled,nullptr));

        // Move the occluding batch while preserving the camera and draw
        // ranges. The very next frame must expose the previously hidden quad.
        const auto initial_quad=near_quad;
        for(auto& vertex:near_quad)vertex.x+=8.f;
        REQUIRE(materials->set_batches(state,batches.data(),
                                       std::uint32_t(batches.size())));
        auto edited=read_frame();
        near_quad=initial_quad;
        REQUIRE(materials->set_batches(state,batches.data(),
                                       std::uint32_t(batches.size())));
        for(int i=0;i<4;++i)draw_checked();

        // Camera cut invalidates the restored occlusion history as well.
        frame.camera_x=8.f;
        for(int i=0;i<4;++i)draw_checked();
        auto moved=read_frame();
        renderer->destroy(state);
        return FramePair{std::move(image),std::move(moved),std::move(edited)};
    }catch(...) {renderer->destroy(state);throw;}
}

inline int run_hiz_gpu_fixture(int argc,char** argv,HiZBackend const& backend) {
    if(argc!=2)return 2;
    HMODULE dll=nullptr;
    HWND window=nullptr;
    bool registered=false;
    HINSTANCE instance=GetModuleHandleW(nullptr);
    wchar_t const* cls=backend.window_class;
    auto release=[&]{
        if(window)DestroyWindow(window);
        if(registered)UnregisterClassW(cls,instance);
        if(dll)FreeLibrary(dll);
    };
    try {
        WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=instance;wc.lpszClassName=cls;
        REQUIRE(RegisterClassW(&wc));registered=true;
        window=CreateWindowW(cls,L"NorthStar GPU HiZ Occlusion",
            WS_OVERLAPPEDWINDOW,10,10,768,512,
            nullptr,nullptr,instance,nullptr);
        REQUIRE(window);
        ShowWindow(window,SW_SHOW);
        dll=LoadLibraryW(std::filesystem::u8path(argv[1]).wstring().c_str());
        REQUIRE(dll);
        auto direct=capture(dll,window,false,backend);
        auto indirect=capture(dll,window,true,backend);
        auto const& static_direct=direct.static_frame;
        auto const& static_cull=indirect.static_frame;
        REQUIRE(static_direct.w==static_cull.w&&
                static_direct.h==static_cull.h);
        auto root=std::filesystem::u8path(argv[1]).parent_path();
        const std::string prefix=backend.filename_prefix;
        save_ppm(root/(prefix+"_hiz_direct.ppm"),static_direct);
        save_ppm(root/(prefix+"_hiz_gpu_indirect.ppm"),static_cull);
        save_ppm(root/(prefix+"_hiz_camera_cut_direct.ppm"),direct.moved_frame);
        save_ppm(root/(prefix+"_hiz_camera_cut_gpu_indirect.ppm"),indirect.moved_frame);
        std::uint64_t difference=0;
        unsigned visible_pixels=0,changed_pixels=0;
        for(std::size_t i=0;i<static_direct.rgba.size();i+=4) {
            int const r=static_direct.rgba[i],g=static_direct.rgba[i+1],b=static_direct.rgba[i+2];
            if(r>75&&r>g*1.35&&r>b*1.35)++visible_pixels;
            int const d=std::max({std::abs(int(static_direct.rgba[i])-int(static_cull.rgba[i])),
                                  std::abs(int(static_direct.rgba[i+1])-int(static_cull.rgba[i+1])),
                                  std::abs(int(static_direct.rgba[i+2])-int(static_cull.rgba[i+2]))});
            difference+=std::uint64_t(d);
            if(d>4)++changed_pixels;
        }
        std::printf("%s HiZ GPU A/B: pixels=%u visible_receiver=%u "
                    "changed_pixels=%u total_difference=%llu\n",
                    backend.name,static_direct.w*static_direct.h,visible_pixels,changed_pixels,
                    static_cast<unsigned long long>(difference));
        REQUIRE(visible_pixels>1000);
        REQUIRE(changed_pixels<100);
        auto require_visible_green=[](const Image& direct_image, const Image& indirect_image,
                                      const char* scenario) {
            REQUIRE(direct_image.w==indirect_image.w && direct_image.h==indirect_image.h);
            unsigned green=0,difference=0;
            for(std::size_t i=0;i<direct_image.rgba.size();i+=4) {
                auto const& a=direct_image.rgba;
                auto const& b=indirect_image.rgba;
                if(a[i+1]>65 && a[i+1]>a[i]*1.35 &&
                   a[i+1]>a[i+2]*1.35)++green;
                if(std::max({std::abs(int(a[i])-int(b[i])),
                             std::abs(int(a[i+1])-int(b[i+1])),
                             std::abs(int(a[i+2])-int(b[i+2]))})>4)
                    ++difference;
            }
            std::printf("HiZ %s: newly visible green=%u "
                        "direct_vs_indirect_changed=%u\n",scenario,green,difference);
            REQUIRE(green>100);
            REQUIRE(difference<100);
        };
        require_visible_green(direct.moved_frame,indirect.moved_frame,"camera cut");
        require_visible_green(direct.edited_frame,indirect.edited_frame,"geometry edit");
        release();return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"%s GPU HiZ indirect culling failed: %s\n",backend.name,e.what());
        release();return 1;
    }
}

} // namespace northstarcpp::tests

#undef REQUIRE
