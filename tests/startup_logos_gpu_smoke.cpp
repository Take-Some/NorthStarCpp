// Actual NorthStar GPU UI compositor acceptance: D3D12/WARP and Vulkan.
// Validates an authored startup logo rendered via the active provider,
// not CPU-only rasterization or a Win32 splash window.
#include "../engine/northstarcpp/modules/editor/window_startup_logos.hpp"
#include "viewport.hpp"
#include "../engine/northstarcpp/modules/editor/window_startup_audio.hpp"
#include <filesystem>
#include <algorithm>
#include <chrono>
#include <iomanip>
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
    Window(unsigned width=768,unsigned height=432) {
        WNDCLASSW cls{};
        cls.lpfnWndProc=DefWindowProcW;
        cls.hInstance=instance;
        cls.lpszClassName=name.c_str();
        require(RegisterClassW(&cls)!=0,"Cannot register test window");
        RECT dimensions{0,0,LONG(width),LONG(height)};
        AdjustWindowRect(&dimensions,WS_POPUP,FALSE);
        hwnd=CreateWindowW(name.c_str(),L"NorthStar GPU startup logo",
            WS_POPUP,32,32,dimensions.right-dimensions.left,
            dimensions.bottom-dimensions.top,nullptr,nullptr,instance,nullptr);
        require(hwnd!=nullptr,"Cannot create GPU test window");
        ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        SetWindowPos(hwnd,nullptr,0,0,int(width),int(height),SWP_NOACTIVATE|SWP_NOZORDER);
        RECT actual{};GetClientRect(hwnd,&actual);
        std::cout<<"QA HWND client="<<actual.right<<"x"<<actual.bottom<<"\n";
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
    if(argc!=3 && argc!=6 && argc!=7)return 2;
    const bool benchmark=argc>=6;
    const bool project_override=argc==7;
    const std::string mode=benchmark?argv[3]:"smoke";
    const unsigned width=benchmark?unsigned(std::stoul(argv[4])):768;
    const unsigned height=benchmark?unsigned(std::stoul(argv[5])):432;
    if(benchmark && (mode!="profile"&&mode!="av"))return 2;
    if(width<320||height<200||width>3840||height>2160)return 2;
    try {
        const std::string backend=argv[1];
        require(backend=="d3d12"||backend=="vulkan","Unrecognized renderer");
        SetEnvironmentVariableA("NORTHSTARCPP_RENDER_PROVIDER",backend.c_str());
        SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HDR","0");
        SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","0");
        SetProcessDPIAware();
        Window window(width,height);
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
        // Explicitly prefer working-tree shaders to installed immutable NSPs.
        // The tests must not pass accidentally using a stale runtime pack.
        auto const local=project/"assets/ui/startup";
        fs::create_directories(local);
        if(project_override) {
            auto authored=fs::absolute(fs::path(argv[6]))/"assets/ui/startup";
            require(fs::is_directory(authored),"Missing project startup assets");
            for(auto const& entry:fs::directory_iterator(authored))
                if(entry.is_regular_file())fs::copy_file(entry.path(),local/entry.path().filename());
        } else for(auto const* name:{"intro.hlsl","intro.spv"})
            fs::copy_file(shared/"ui/startup"/name,local/name);
        viewport.set_asset_sources(project,{}, {},shared);
        auto options=northstarcpp::startup_logos::load(project,shared);
        require(options.cards.size()==1,"Official cinematic must use exactly one logo");
        require(options.cinematic,"Official startup manifest must enable cinematic presentation");
        require(options.volumetric_background,"Continuous cinematic background missing");
        northstarcpp::startup_logos::Sequence cinematic;
        cinematic.configure(options);
        auto cinema_start=northstarcpp::startup_logos::Clock::time_point{};
        northstarcpp::UiDocument cinema_frame;
        require(cinematic.sample(cinema_start,cinema_frame),"Cannot start cinematic timeline");
        for(auto const& node:cinema_frame.nodes)
            require(node.id!="__intro.progress" && node.id!="__intro.skip",
                "Loading indicators are visible in studio presentation");
        std::ifstream analysis_file((project_override?project/"assets":shared)/options.audio_envelope,std::ios::binary);
        require(bool(analysis_file),"Missing author-provided MP3 loudness analysis");
        std::string analysis_json((std::istreambuf_iterator<char>(analysis_file)),
                                  std::istreambuf_iterator<char>());
        const auto analysis=northstarcpp::startup_logos::AudioEnvelope::parse(
            analysis_json);
        require(options.audio_cues.size()==1&&
            options.audio_cues[0].asset==analysis.source_nac&&
            options.audio_cues[0].track_id==analysis.track_id,
            "Audio analysis and authored master cue identity mismatch");
        const float card_duration=float(options.cards[0].duration_ms);
        std::array<float,3> rise{
            analysis.onset_ms[0]/card_duration,
            analysis.onset_ms[1]/card_duration,
            analysis.onset_ms[2]/card_duration
        };
        northstarcpp::Scene blank;
        blank.version=3;
        blank.name="Startup audio-synchronized GPU logo QA";
        if(benchmark) {
            using Clock=northstarcpp::startup_logos::Clock;
            using namespace northstarcpp::startup_logos;
            auto draw_at=[&](std::uint32_t ms) {
                northstarcpp::UiDocument frame;
                require(cinematic.sample_at(ms,frame),"Benchmark frame outside timeline");
                bool reactive=ms<options.cards[0].duration_ms;
                viewport.set_startup_volume(float(ms)/1000.f,
                    volume_visibility(ms,cinematic.total_duration_ms()),gpu_logo_pose(options,ms));
                viewport.set_startup_logo_reveal(reactive,
                    reactive?float(ms)/card_duration:0.f,analysis.level_at(ms),
                    rise,analysis.bands_at(ms),card_duration/1000.f);
                viewport.set_ui_document(std::move(frame));
                viewport.draw(blank,-2,false,nullptr,nullptr,false);
            };
            auto summarize=[](char const* name,std::vector<double> values) {
                if(values.empty()){std::cout<<name<<"=unavailable ";return;}
                std::sort(values.begin(),values.end());
                double sum=0.;for(auto v:values)sum+=v;
                std::cout<<name<<"_n="<<values.size()<<" "
                         <<name<<"_mean="<<sum/values.size()<<" "
                         <<name<<"_p95="<<values[std::size_t(.95*(values.size()-1))]<<" "
                         <<name<<"_max="<<values.back()<<" ";
            };
            std::vector<double> cpu,gpu,hud,skew;
            std::cout<<std::fixed<<std::setprecision(3);
            // Warm GPU pipeline and asset cache outside the measurement.
            draw_at(2100);draw_at(2100);
            if(mode=="profile") {
                for(unsigned i=0;i<12;++i) {
                    auto start=Clock::now();
                    draw_at(1800+i*90);
                    cpu.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
                    if(auto stats=viewport.gpu_frame_timing()) {
                        gpu.push_back(stats->total_gpu_ms);hud.push_back(stats->hud_gpu_ms);
                    }
                }
            } else {
                AudioPlayback playback(project,shared);
                playback.load_reactivity(options.audio_envelope);
                // Device clock uses original PCM, but don't interrupt other
                // applications with audible QA playback.
                auto cues=options.audio_cues;
                for(auto& cue:cues)cue.gain=0.f;
                playback.tick(0,cues);
                auto deadline=Clock::now()+std::chrono::seconds(20);
                bool completed=false;
                for(unsigned i=0;i<3000&&Clock::now()<deadline;++i) {
                    auto before=playback.device_timeline_ms(Clock::now());
                    if(!before){Sleep(10);continue;}
                    if(*before>=cinematic.total_duration_ms()){completed=true;break;}
                    auto start=Clock::now();
                    draw_at(*before);
                    auto after=playback.device_timeline_ms(Clock::now());
                    cpu.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
                    if(after)skew.push_back(double(*after)-double(*before));
                    if(auto stats=viewport.gpu_frame_timing()){
                        gpu.push_back(stats->total_gpu_ms);hud.push_back(stats->hud_gpu_ms);
                    }
                }
                require(!skew.empty(),"Device clock unavailable for A/V QA");
                require(completed,"Device-clock sequence did not reach final blackout");
            }
            // Verify the actual GPU render resolution, not just requested HWND.
            require(viewport.request_scene_frame_capture(),"Profile capture unavailable");
            draw_at(project_override?4260u:2700u);
            std::optional<northstarcpp::Viewport::CapturedFrame> capture;
            for(unsigned i=0;i<500;++i){capture=viewport.read_scene_frame_capture();if(capture)break;Sleep(4);}
            require(bool(capture),"Profile capture failed");
            std::cout<<"QA captured "<<capture->width<<"x"<<capture->height
                     <<" requested "<<width<<"x"<<height<<"\n";
            require(capture->width==width&&capture->height==height,"Requested QA resolution differs from GPU target");
            if(project_override) {
                save_ppm(fs::current_path()/("seaofdunes_main_"+backend+"_peak.ppm"),*capture);
                // Sample the authored final signature across both measured accents.
                for(auto ms:{4740u,4940u,5180u,5420u,5700u,5940u}) {
                    if(ms>=cinematic.total_duration_ms())continue;
                    require(viewport.request_scene_frame_capture(),"Signature capture unavailable");
                    draw_at(ms);
                    std::optional<northstarcpp::Viewport::CapturedFrame> signature;
                    for(unsigned i=0;i<500;++i){signature=viewport.read_scene_frame_capture();if(signature)break;Sleep(4);}
                    require(bool(signature),"Signature capture failed");
                    unsigned bright=0;
                    std::uint64_t energy=0;
                    for(std::size_t i=0;i+3<signature->rgba.size();i+=4) {
                        auto const* px=signature->rgba.data()+i;
                        energy+=unsigned(px[0])+px[1]+px[2];
                        if(px[0]>90&&px[1]>105&&px[2]>110)++bright;
                    }
                    require(bright>1000,"Logo disappeared during final signature");
                    save_ppm(fs::current_path()/("seaofdunes_main_"+backend+"_signature_"+std::to_string(ms)+".ppm"),*signature);
                    std::cout<<"SIGNATURE "<<backend<<" ms="<<ms<<" bright="<<bright<<" energy="<<energy<<"\n";
                }
                require(viewport.request_scene_frame_capture(),"Final capture unavailable");
                draw_at(cinematic.total_duration_ms()-1);
                std::optional<northstarcpp::Viewport::CapturedFrame> ending;
                for(unsigned i=0;i<500;++i){ending=viewport.read_scene_frame_capture();if(ending)break;Sleep(4);}
                require(bool(ending),"Final capture failed");
                unsigned max_channel=0;
                for(std::size_t i=0;i+3<ending->rgba.size();i+=4)
                    for(unsigned c=0;c<3;++c)max_channel=std::max(max_channel,unsigned(ending->rgba[i+c]));
                require(max_channel<=1,"Project final blackout failed");
                std::cout<<"PROJECT_MASTER "<<analysis.source_nac<<" track="<<analysis.track_id
                         <<" duration_ms="<<cinematic.total_duration_ms()<<" final_max_rgb="<<max_channel<<"\n";
            }
            std::cout<<"CINEMATIC_QA "<<backend<<" "<<mode<<" "
                     <<capture->width<<"x"<<capture->height<<" ";
            summarize("cpu_submit_ms",cpu);summarize("gpu_ms",gpu);
            summarize("hud_gpu_ms",hud);summarize("audio_advance_during_draw_ms",skew);
            std::cout<<"\n";
            return 0;
        }
        const std::array<std::uint32_t,4> stages{360,1020,1750,2700};
        const std::array<char const*,4> labels{
            "blurred","ripple1","ripple2","sharp"
        };
        std::vector<std::uint8_t> previous;
        std::uint64_t accumulated_difference=0;
        std::array<std::uint64_t,4> light_pixels{};
        for(std::size_t stage=0;stage<stages.size();++stage) {
            const float progress=stages[stage]/card_duration;
            require(cinematic.sample(cinema_start+std::chrono::milliseconds(stages[stage]),
                                     cinema_frame),"Cannot evaluate actual authored pose");
            viewport.set_startup_volume(float(stages[stage])/1000.f,
                northstarcpp::startup_logos::volume_visibility(stages[stage],cinematic.total_duration_ms()),
                northstarcpp::startup_logos::gpu_logo_pose(options,stages[stage]));
            viewport.set_ui_document(cinema_frame);
            viewport.set_startup_logo_reveal(
                true,progress,analysis.level_at(stages[stage]),rise,
                analysis.bands_at(stages[stage]),card_duration/1000.f);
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
            std::uint64_t energy_sum=0, nonblack=0;
            for(std::size_t i=0;i+3<frame->rgba.size();i+=4) {
                energy_sum+=frame->rgba[i]+frame->rgba[i+1]+frame->rgba[i+2];
                if(frame->rgba[i]+frame->rgba[i+1]+frame->rgba[i+2]>30)++nonblack;
            }
            std::cout<<"Optical stage "<<stage<<" bright="<<lit
                     <<" nonblack="<<nonblack<<" RGB_energy="<<energy_sum<<"\n";
            require(nonblack>frame->width*frame->height/20u,
                    "Boot texture absent from GPU framebuffer");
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
        require(light_pixels.back()>1000 &&
                light_pixels.back()>light_pixels.front()+500,
                "Cinematic logo does not reach a clearly luminous resolved state");
        require(accumulated_difference>25000,
                "Audio keyframes failed to animate GPU blur/ripple/light");
        std::cout<<"GPU startup audio-locked logo PASS provider="<<backend
                 <<" changed_rgb_sum="<<accumulated_difference
                 <<" visual_stages=4 (blurred, ripple1, ripple2, sharp)"
                 <<" bright_pixels=";
        for(auto pixels:light_pixels)std::cout<<pixels<<",";
        std::cout<<"\n";
        // The old credit boundaries must retain the same image and effect.
        northstarcpp::startup_logos::Sequence sequencer;
        sequencer.configure(options);
        auto const begin=northstarcpp::startup_logos::Clock::now();
        northstarcpp::UiDocument sequence_start;
        require(sequencer.sample(begin,sequence_start),"Cannot initialize single shot");
        std::uint64_t hold_delta=0;
        std::vector<std::uint8_t> last;
        for(auto ms:{4100u,4440u,5720u,6220u,7080u,7500u,8400u,10850u}) {
            northstarcpp::UiDocument overlay;
            require(sequencer.sample_at(ms,overlay),"Single logo shot ended early");
            require(sequencer.active_logos()==std::vector<std::size_t>{0},
                "Unexpected logo switch during hold");
            unsigned images=0;
            for(auto const& node:overlay.nodes) {
                if(node.kind==NORTHSTAR_UI_IMAGE)++images;
                require(node.kind!=NORTHSTAR_UI_TEXT,"Technology text leaked into shot");
            }
            require(images==1,"Unexpected image count during hold");
            viewport.set_startup_volume(float(ms)/1000.f,
                northstarcpp::startup_logos::volume_visibility(ms,sequencer.total_duration_ms()),
                northstarcpp::startup_logos::gpu_logo_pose(options,ms));
            viewport.set_startup_logo_reveal(true,float(ms)/card_duration,
                analysis.level_at(ms),rise,analysis.bands_at(ms),card_duration/1000.f);
            viewport.set_ui_document(std::move(overlay));
            viewport.draw(blank,-2,false,nullptr,nullptr,false);
            require(viewport.request_scene_frame_capture(),"Hold capture unavailable");
            viewport.draw(blank,-2,false,nullptr,nullptr,false);
            std::optional<northstarcpp::Viewport::CapturedFrame> frame;
            for(unsigned i=0;i<400;++i) {
                frame=viewport.read_scene_frame_capture();
                if(frame)break;
                Sleep(4);
            }
            require(bool(frame),"Hold frame unavailable");
            unsigned bright=0;
            for(std::size_t i=0;i+3<frame->rgba.size();i+=4) {
                if(frame->rgba[i]>90&&frame->rgba[i+1]>105&&frame->rgba[i+2]>110)++bright;
                if(!last.empty())for(unsigned c=0;c<3;++c)
                    hold_delta+=std::abs(int(last[i+c])-int(frame->rgba[i+c]));
            }
            require(bright>1000,"NorthStar wordmark disappeared during hold");
            last=frame->rgba;
            save_ppm(fs::current_path()/("startup_logo_"+backend+"_hold_"+std::to_string(ms)+".ppm"),*frame);
            std::cout<<"Single shot "<<backend<<" at_ms="<<ms<<" bright="<<bright<<"\n";
        }
        require(hold_delta>12000,"Cinematic hold has no motion or light variation");
        std::uint64_t last_energy=0,mid_energy=0;
        for(auto ms:{9600u,12299u}){
            northstarcpp::UiDocument ending;
            require(sequencer.sample(begin+std::chrono::milliseconds(ms),ending),
                    "Cinematic ending timeline unavailable");
            viewport.set_startup_volume(float(ms)/1000.f,
                northstarcpp::startup_logos::volume_visibility(ms,sequencer.total_duration_ms()),
                northstarcpp::startup_logos::gpu_logo_pose(options,ms));
            viewport.set_startup_logo_reveal(true,float(ms)/card_duration,analysis.level_at(ms),rise,analysis.bands_at(ms),card_duration/1000.f);
            viewport.set_ui_document(std::move(ending));
            viewport.draw(blank,-2,false,nullptr,nullptr,false);
            require(viewport.request_scene_frame_capture(),"Cannot capture ending");
            viewport.draw(blank,-2,false,nullptr,nullptr,false);
            std::optional<northstarcpp::Viewport::CapturedFrame> frame;
            for(unsigned i=0;i<400;++i){
                frame=viewport.read_scene_frame_capture();
                if(frame)break;
                Sleep(4);
            }
            require(bool(frame),"No ending framebuffer");
            std::uint64_t energy=0;
            for(std::size_t i=0;i+3<frame->rgba.size();i+=4)
                energy+=frame->rgba[i]+frame->rgba[i+1]+frame->rgba[i+2];
            if(ms==9600u)mid_energy=energy;else last_energy=energy;
            save_ppm(fs::current_path()/("startup_logo_"+backend+
                (ms==9600u?"_outro.ppm":"_blackout.ppm")),*frame);
        }
        std::cout<<"Cinematic blackout: mid="<<mid_energy<<" end="<<last_energy<<"\n";
        require(last_energy<mid_energy/4,"Cinematic ending did not fade to dark");
        viewport.reset_ui_shader_overrides();
        viewport.set_ui_document(northstarcpp::UiDocument{});
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"GPU startup logos FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
