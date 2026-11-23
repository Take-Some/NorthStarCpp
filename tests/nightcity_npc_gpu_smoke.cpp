// Real GPU acceptance: native Ellie/Isaac YDD, YMT, YCD and skinning.
// Captures renderer-owned RGBA rather than using Win32 BitBlt (which can
// return the compositor's white background on modern swapchains).
#include <windows.h>
#include <northstarcpp/camera.hpp>
#include <northstarcpp/scene.hpp>
#include <northstarcpp/sky_environment.hpp>
#include "viewport.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace northstarcpp;
namespace {
void require(bool x,char const* message) {
    if(!x)throw std::runtime_error(message);
}
void save_ppm(std::filesystem::path const& path,
              Viewport::CapturedFrame const& frame) {
    std::ofstream out(path,std::ios::binary);
    if(!out)throw std::runtime_error("Cannot write QA frame");
    out<<"P6\n"<<frame.width<<" "<<frame.height<<"\n255\n";
    for(std::size_t i=0;i<frame.rgba.size();i+=4)
        out.write(reinterpret_cast<char const*>(&frame.rgba[i]),3);
}
std::size_t changed(Viewport::CapturedFrame const& a,
                    Viewport::CapturedFrame const& b) {
    require(a.width==b.width && a.height==b.height &&
            a.rgba.size()==b.rgba.size(),
            "GPU scene captures have different dimensions");
    std::size_t n=0;
    for(std::size_t i=0;i<a.rgba.size();i+=4) {
        unsigned int delta=0;
        for(int channel=0;channel<3;++channel)
            delta+=std::abs(int(a.rgba[i+channel])-int(b.rgba[i+channel]));
        if(delta>24)++n;
    }
    return n;
}
}
int main(int argc,char** argv) {
    if(argc!=4 && argc!=5 && argc!=6)return 2;
    const std::string slug=argc>=5?argv[4]:"ellie";
    const std::string garment=argc==6?argv[5]:"";
    const std::string capture_id=garment.empty()?slug:slug+"_"+garment;
    const bool roads=slug=="female_corporate_01" ||
        slug=="female_casual_02" || slug=="female_streetworn_01" ||
        slug=="female_punk_01";
    if(!roads && slug!="ellie" && slug!="isaac")return 2;
    std::string const base=roads?
        "characters/humanoid/variants/female_urban_01/animations/" :
        "animations/npcs/"+slug+"_locomotion.ycd@";
    std::string const idle_clip=roads?base+"idle.ycd@idle":base+"npc-idle";
    std::string const walk_clip=roads?base+"walk.ycd@walk":base+"npc-walk";
    std::string const run_clip=roads?base+"run.ycd@run":std::string{};
    const HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"NorthStar NPC Actual GPU Skin QA";
    if(!RegisterClassW(&wc))return 3;
    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,L"NPC actual YMT/YCD QA",
            WS_OVERLAPPEDWINDOW,100,100,800,600,
            nullptr,nullptr,instance,nullptr);
    if(!hwnd)return 4;
    ShowWindow(hwnd,SW_SHOWNA);UpdateWindow(hwnd);
    try {
        Viewport viewport(hwnd,false);
        viewport.set_asset_sources(argv[1],{}, {},argv[2]);
        // Bright, repeatable midday sun (no clouds, exposure or time drift)
        // makes skin seams, UV errors and garment clipping visually inspectable.
        SkySettings studio_lighting;
        studio_lighting.enabled=true;
        studio_lighting.paused=true;
        studio_lighting.sun=true;
        studio_lighting.moon=false;
        studio_lighting.clouds=false;
        studio_lighting.stars=false;
        studio_lighting.cloud_coverage=0.;
        studio_lighting.time_of_day=12.;
        studio_lighting.sun_intensity=3.0;
        SkyEnvironment qa_sky(studio_lighting);
        viewport.set_sky_environment(qa_sky);
        Scene scene;
        scene.version=3;
        scene.name="Native NPC GPU skinning acceptance";
        SceneObject actor;
        actor.name=roads?"Living Roads "+slug:
            (slug=="ellie"?"NPC Ellie":"NPC Isaac");
        actor.node.id=slug=="ellie"?155u:156u;
        actor.node.visible=true;
        actor.node.collision=false;
        actor.node.asset=roads?
            "characters/humanoid/variants/"+slug+"/models/"+slug+".ydd" :
            "characters/"+slug+"/models/"+slug+".ydd";
        actor.position={0.f,0.f,0.f};
        actor.size=1.f;
        actor.color=0xffffff;
        scene.objects.push_back(actor);
        if(roads) {
            // Flat reference floor for shoe/terrain contact inspection.
            SceneObject floor;
            floor.name="QA floor";
            floor.node.id=9001u;
            floor.node.visible=true;
            floor.node.collision=false;
            // Native procedural cube has a positive Y extent; offset down
            // until the photographed source feet at local Y~=0 are exposed.
            floor.position={0.f,-.52f,0.f};
            floor.node.scale={16.f,.14f,16.f};
            floor.size=1.f;
            floor.color=0x444a51;
            scene.objects.push_back(floor);
        }
        if(!garment.empty()) {
            if(!roads ||(garment!="formal_vest" && garment!="lab_shirt" &&
                         garment!="misty_blouse" && garment!="casual_tank"))
                throw std::invalid_argument("Unsupported QA garment model");
            auto const new_model="characters/garments/"+garment+
                "/models/"+garment+".ydd";
            auto const composite=viewport.set_scene_appearance_slot(
                actor.node.id,actor.node.asset,"UpperBody",new_model);
            require(composite.find("_appearance/")!=std::string::npos,
                    "Original modular upper-body YDD not composed");
            std::cout<<"NPC GPU source garment="<<new_model<<"\n";
        }
        if(roads) {
            // Exercise the TRUE composed cloth/hair + accessory YDD, not
            // only the baseline source model. This is a live renderer test.
            const std::string accessory=slug=="female_corporate_01"?
                "necklace_gold":slug=="female_casual_02"?
                "scarf_denim":slug=="female_streetworn_01"?
                "street_scarf_goggles":"punk_gold_goggles";
            auto const path="characters/accessories/"+accessory+
                "/models/"+accessory+".ydd";
            auto const virtual_ydd=viewport.set_scene_appearance_slot(
                actor.node.id,actor.node.asset,"Accessories",path);
            require(virtual_ydd.find("_appearance/")!=std::string::npos,
                    "Native modular accessories not composed");
            std::cout<<"NPC GPU original accessory source="<<path<<"\n";
        }
        scene.components.push_back({actor.node.id,"engine.model.animation",1,
          idle_clip});
        CameraPose eye{};
        eye.position=roads?Vector3{0.f,1.05f,-2.65f}:
            Vector3{0.f,1.45f,-3.4f};
        eye.yaw=0.f;
        eye.pitch=0.f;
        eye.fov_y_degrees=roads?54.f:65.f;
        Viewport::CapturedFrame idle{},walk{};
        auto draw=[&] {
            viewport.draw(scene,-2,false,nullptr,nullptr,false,&eye,
                          nullptr,false);
        };
        bool ready=false;
        for(int i=0;i<145;++i) {
            draw();
            if(viewport.asset_stats().native_meshes>0) {
                ready=true;
                if(i>8)break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
        }
        require(ready,"Actual Ellie YDD did not stream into GPU viewport");
        viewport.set_scene_animation_override(actor.node.id,
            idle_clip,1.f);
        for(int frame=0;frame<14;++frame) {
            if(frame==13)require(viewport.request_scene_frame_capture(),
                                "No native GPU capture ABI");
            draw();
            std::this_thread::sleep_for(std::chrono::milliseconds(35));
            if(frame==13) {
                auto result=viewport.read_scene_frame_capture();
                require(result.has_value(),"GPU idle capture unavailable");
                idle=std::move(*result);
            }
        }
        viewport.set_scene_animation_override(actor.node.id,
            walk_clip,1.8f);
        auto out=std::filesystem::path(argv[3]);
        std::filesystem::create_directories(out);
        std::vector<std::pair<int,Viewport::CapturedFrame>> gaitFrames;
        for(int frame=0;frame<54;++frame) {
            const bool capture=frame==6||frame==16||frame==27||
                               frame==38||frame==53;
            if(capture)require(viewport.request_scene_frame_capture(),
                              "No native GPU capture ABI");
            draw();
            std::this_thread::sleep_for(std::chrono::milliseconds(35));
            if(capture) {
                auto result=viewport.read_scene_frame_capture();
                require(result.has_value(),"GPU walk phase capture unavailable");
                save_ppm(out/(capture_id+"_walk_"+std::to_string(frame)+".ppm"),*result);
                gaitFrames.emplace_back(frame,std::move(*result));
            }
        }
        require(gaitFrames.size()==5,"Missing gait phase capture");
        walk=gaitFrames.back().second;
        for(std::size_t j=1;j<gaitFrames.size();++j) {
            auto const moved=changed(gaitFrames[j-1].second,
                                      gaitFrames[j].second);
            std::cout<<slug<<" GPU gait "<<gaitFrames[j-1].first
                     <<"->"<<gaitFrames[j].first<<" pixelChanges="
                     <<moved<<"\n";
            // Reject the old immutable-GPU-mesh bug (about 300-550 pixels).
            require(moved>800,
                "CPU skinned NPC animation frozen in immutable GPU mesh cache");
        }
        // Run is a separate exact YCD. Capture several GPU gait phases,
        // not a procedural speed-up of the walk animation.
        if(roads) {
            viewport.set_scene_animation_override(actor.node.id,
                run_clip,1.3f);
            std::vector<std::pair<int,Viewport::CapturedFrame>> running;
            for(int frame=0;frame<42;++frame) {
                const bool capture=frame==9||frame==19||frame==30||frame==41;
                if(capture)require(viewport.request_scene_frame_capture(),
                                   "No real GPU capture for running NPC");
                draw();
                std::this_thread::sleep_for(std::chrono::milliseconds(28));
                if(capture) {
                    auto data=viewport.read_scene_frame_capture();
                    require(data.has_value(),"Missing real GPU run capture");
                    save_ppm(out/(capture_id+"_run_"+std::to_string(frame)+".ppm"),*data);
                    running.emplace_back(frame,std::move(*data));
                }
            }
            require(running.size()==4,"Missing source animation run poses");
            for(std::size_t j=1;j<running.size();++j) {
                auto diff=changed(running[j-1].second,running[j].second);
                std::cout<<slug<<" GPU run pose "<<running[j].first
                         <<" changedPixels="<<diff<<"\n";
                require(diff>800,"Real source NPC run pose is frozen");
            }
            save_ppm(out/(capture_id+"_run.ppm"),running.back().second);
            require(changed(idle,running.back().second)>1800,
                    "Source run YCD has no visible GPU deformation");
        }
        if(roads) {
            // Same idle pose in warmer evening sunlight for PBR comparison.
            qa_sky.set_time(18.);
            viewport.set_sky_environment(qa_sky);
            viewport.set_scene_animation_override(actor.node.id,idle_clip,1.f);
            for(int frame=0;frame<8;++frame) {
                if(frame==7)require(viewport.request_scene_frame_capture(),
                                   "Evening GPU exposure capture unavailable");
                draw();
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                if(frame==7) {
                    auto dusk=viewport.read_scene_frame_capture();
                    require(dusk.has_value(),"No actual evening GPU frame");
                    save_ppm(out/(capture_id+"_evening.ppm"),*dusk);
                }
            }
        }
        std::filesystem::create_directories(out);
        if(roads&&!garment.empty()) {
            viewport.set_scene_animation_override(actor.node.id,walk_clip,1.f);
            for(auto angle:{45.f,-45.f,90.f,-90.f}) {
                scene.objects.front().node.rotation.y=angle;
                for(int j=0;j<9;++j) {
                    if(j==8)require(viewport.request_scene_frame_capture(),
                                   "Missing turn capture request");
                    draw();
                    std::this_thread::sleep_for(std::chrono::milliseconds(27));
                }
                auto turn=viewport.read_scene_frame_capture();
                require(turn.has_value(),"NPC turn GPU capture failed");
                save_ppm(out/(capture_id+"_turn_"+
                    std::to_string(int(angle))+".ppm"),*turn);
                require(changed(idle,*turn)>1200,
                        "NPC turned source outfit remained unchanged");
            }
            scene.objects.front().node.rotation.y=0.f;
        }
        if(roads&&!garment.empty()) {
            eye.position={0.f,1.29f,-1.28f};
            eye.fov_y_degrees=42.f;
            qa_sky.set_time(12.);
            viewport.set_sky_environment(qa_sky);
            viewport.set_scene_animation_override(actor.node.id,walk_clip,1.f);
            for(auto const angle:{0.f,45.f,-45.f,90.f,-90.f}) {
                scene.objects.front().node.rotation.y=angle;
                for(int i=0;i<9;++i) {
                    if(i==8)require(viewport.request_scene_frame_capture(),
                                    "NPC closeup GPU capture unavailable");
                    draw();
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
                auto frame=viewport.read_scene_frame_capture();
                require(frame.has_value(),"No closeup GPU image");
                save_ppm(out/(capture_id+"_closeup_"+
                    std::to_string(int(angle))+".ppm"),*frame);
            }
            scene.objects.front().node.rotation.y=0.f;
        }
        save_ppm(out/(capture_id+"_idle.ppm"),idle);
        save_ppm(out/(capture_id+"_walk.ppm"),walk);
        auto const difference=changed(idle,walk);
        std::cout<<"Native "<<slug<<" GPU YCD provider="
            <<viewport.renderer_provider_name()
            <<" changed_pixels="<<difference
            <<" resolution="<<idle.width<<"x"<<idle.height
            <<" native_meshes="<<viewport.asset_stats().native_meshes<<"\n";
        require(difference>1800,
                "Real NPC GPU images do not show animated pose change");
        std::cout<<"Native "<<slug<<" YCD GPU acceptance: PASS\n";
    } catch(std::exception const& e) {
        std::cerr<<"Native NPC GPU test FAIL: "<<e.what()<<"\n";
        DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName,instance);
        return 5;
    }
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName,instance);
    return 0;
}
