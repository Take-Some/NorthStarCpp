// Actual NorthStar GPU UI compositor acceptance: D3D12/WARP and Vulkan.
// Validates an authored startup logo rendered via the active provider,
// not CPU-only rasterization or a Win32 splash window.
#include "../engine/northstarcpp/modules/editor/window_startup_logos.hpp"
#include "viewport.hpp"
#include "../engine/northstarcpp/modules/editor/window_startup_audio.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <windows.h>

namespace {
namespace fs=std::filesystem;
void require(bool ok,char const* why) {
    if(!ok)throw std::runtime_error(why);
}
struct Window {
    HINSTANCE instance=GetModuleHandleW(nullptr);
    std::wstring name=L"NorthStarStartupLogoGpuSmoke";
    HWND hwnd=nullptr;
    Window() {
        WNDCLASSW cls{};
        cls.lpfnWndProc=DefWindowProcW;
        cls.hInstance=instance;
        cls.lpszClassName=name.c_str();
        require(RegisterClassW(&cls)!=0,"Cannot register test window");
        hwnd=CreateWindowW(name.c_str(),L"NorthStar GPU startup logo",
            WS_OVERLAPPEDWINDOW,32,32,780,520,nullptr,nullptr,instance,nullptr);
        require(hwnd!=nullptr,"Cannot create GPU test window");
        ShowWindow(hwnd,SW_SHOW);
    }
    ~Window() {
        if(hwnd)DestroyWindow(hwnd);
        UnregisterClassW(name.c_str(),instance);
    }
};
void save_ppm(fs::path const& output,northstarcpp::Viewport::CapturedFrame const& frame) {
    std::ofstream stream(output,std::ios::binary);
    require(bool(stream),"Cannot write logo GPU frame");
    stream<<"P6\n"<<frame.width<<" "<<frame.height<<"\n255\n";
    for(std::size_t i=0;i+3<frame.rgba.size();i+=4)
        stream.write(reinterpret_cast<char const*>(frame.rgba.data()+i),3);
    require(bool(stream),"Cannot complete logo GPU image");
}
}
int main(int argc,char** argv) {
    if(argc!=3)return 2;
    try {
        const std::string backend=argv[1];
        require(backend=="d3d12"||backend=="vulkan","Unrecognized renderer");
        SetEnvironmentVariableA("NORTHSTARCPP_RENDER_PROVIDER",backend.c_str());
        SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HDR","0");
        SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","0");
        Window window;
        northstarcpp::Viewport viewport(window.hwnd,false);
        require(viewport.renderer_provider_name().find(backend)!=std::string::npos,
                "Wrong provider selected");
        fs::path shared=fs::absolute(fs::path(argv[2]));
        require(fs::is_directory(shared),"Shared shader assets not found");
        // Set the project VFS first: both shader paths must load through it.
        fs::path project=fs::temp_directory_path()/
            ("northstar-intro-vfs-"+std::to_string(GetCurrentProcessId()));
        fs::create_directories(project);
        struct Cleanup {
            fs::path path;
            ~Cleanup(){std::error_code e;fs::remove_all(path,e);}
        } cleanup{project};
        viewport.set_asset_sources(project,{}, {},shared);
        auto options=northstarcpp::startup_logos::load({},shared);
        require(options.cards.size()>=1,"Missing startup logo manifest");
        const auto ui=northstarcpp::startup_logos::document(
            options,options.cards[0],.50f);
        viewport.set_ui_document(ui);
        std::ifstream analysis_file(shared/options.audio_envelope,std::ios::binary);
        require(bool(analysis_file),"Missing author-provided MP3 loudness analysis");
        std::string analysis_json((std::istreambuf_iterator<char>(analysis_file)),
                                  std::istreambuf_iterator<char>());
        const auto analysis=northstarcpp::startup_logos::AudioEnvelope::parse(
            analysis_json);
        const float card_duration=float(options.cards[0].duration_ms);
        std::array<float,3> rise{
            analysis.onset_ms[0]/card_duration,
            analysis.onset_ms[1]/card_duration,
            analysis.onset_ms[2]/card_duration
        };
        northstarcpp::Scene blank;
        blank.version=3;
        blank.name="Startup audio-synchronized GPU logo QA";
        const std::array<std::uint32_t,4> stages{360,1020,1750,2700};
        const std::array<char const*,4> labels{
            "blurred","ripple1","ripple2","sharp"
        };
        std::vector<std::uint8_t> previous;
        std::uint64_t accumulated_difference=0;
        std::array<std::uint64_t,4> light_pixels{};
        for(std::size_t stage=0;stage<stages.size();++stage) {
            const float progress=stages[stage]/card_duration;
            viewport.set_startup_logo_reveal(
                true,progress,analysis.level_at(stages[stage]),rise);
            viewport.draw(blank,-2,false,nullptr,nullptr,false);
            require(viewport.request_scene_frame_capture(),
                    "GPU frame capture unsupported");
            viewport.draw(blank,-2,false,nullptr,nullptr,false);
            std::optional<northstarcpp::Viewport::CapturedFrame> frame;
            for(unsigned i=0;i<400;++i) {
                frame=viewport.read_scene_frame_capture();
                if(frame)break;
                Sleep(4);
            }
            require(bool(frame),"GPU failed to capture audio-keyframed logo");
            require(frame->width>300&&frame->height>200,
                    "GPU intro frame is too small");
            std::uint64_t lit=0;
            for(std::size_t i=0;i+3<frame->rgba.size();i+=4)
                if(frame->rgba[i]>90 && frame->rgba[i+1]>105 &&
                   frame->rgba[i+2]>110)++lit;
            require(lit>200,"Boot wallpaper/logo absent from GPU framebuffer");
            light_pixels[stage]=lit;
            auto const out=fs::current_path()/
                ("startup_logo_"+backend+"_"+labels[stage]+".ppm");
            save_ppm(out,*frame);
            if(!previous.empty()) {
                require(previous.size()==frame->rgba.size(),
                        "Unexpected viewport resize during GPU timeline");
                for(std::size_t i=0;i+3<previous.size();i+=4) {
                    accumulated_difference+=
                        std::abs(int(previous[i])-int(frame->rgba[i]))+
                        std::abs(int(previous[i+1])-int(frame->rgba[i+1]))+
                        std::abs(int(previous[i+2])-int(frame->rgba[i+2]));
                }
            }
            previous=frame->rgba;
            if(stage+1==stages.size())
                save_ppm(fs::current_path()/
                    ("startup_logos_"+backend+".ppm"),*frame);
        }
        require(accumulated_difference>25000,
                "Audio keyframes failed to animate GPU blur/ripple/light");
        std::cout<<"GPU startup audio-locked logo PASS provider="<<backend
                 <<" changed_rgb_sum="<<accumulated_difference
                 <<" visual_stages=4 (blurred, ripple1, ripple2, sharp)"
                 <<" bright_pixels=";
        for(auto pixels:light_pixels)std::cout<<pixels<<",";
        std::cout<<"\n";
        viewport.reset_ui_shader_overrides();
        viewport.set_ui_document(northstarcpp::UiDocument{});
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"GPU startup logos FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
