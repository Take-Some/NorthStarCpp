// GPU regression for ADS/shot-induced pistol disappearance.
// Uses real Abby and pistol YDD/YCD with the production Viewport,
// and compares provider-owned RGBA images with the equipped pistol
// temporarily hidden at the SAME camera/animation pose.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <northstarcpp/camera.hpp>
#include <northstarcpp/scene.hpp>
#include "viewport.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace northstarcpp;
namespace {
void require(bool value,std::string const& message) {
    if(!value)throw std::runtime_error(message);
}
Viewport::CapturedFrame capture(Viewport& viewport,Scene const& scene,
                                CameraPose const& camera,bool paused) {
    require(viewport.request_scene_frame_capture(),"GPU RGBA capture unsupported");
    viewport.draw(scene,-2,false,nullptr,nullptr,paused,&camera,nullptr,false);
    auto frame=viewport.read_scene_frame_capture();
    if(!frame && viewport.renderer_provider_name()=="vulkan") {
        // Vulkan capture is asynchronous: the readback fence is harvested
        // on the following completed render frame, not the request frame.
        viewport.draw(scene,-2,false,nullptr,nullptr,paused,&camera,nullptr,false);
        frame=viewport.read_scene_frame_capture();
    }
    require(frame && frame->width>0 && frame->height>0 &&
        frame->rgba.size()==std::size_t(frame->width)*frame->height*4,
        "GPU RGBA frame unavailable");
    return std::move(*frame);
}
std::size_t difference(Viewport::CapturedFrame const& a,
                       Viewport::CapturedFrame const& b,int threshold=90) {
    require(a.width==b.width && a.height==b.height &&
            a.rgba.size()==b.rgba.size(),"GPU capture size changed");
    const auto width=a.width,height=a.height;
    std::size_t total=0;
    // The real pistol appears within the central 90% of the first-person
    // image. Avoid peripheral animated world geometry and UI.
    for(std::size_t y=height/20;y<height*19/20;++y)
        for(std::size_t x=width/20;x<width*19/20;++x) {
            const auto idx=(y*width+x)*4;
            const int dr=std::abs(int(a.rgba[idx])-int(b.rgba[idx]));
            const int dg=std::abs(int(a.rgba[idx+1])-int(b.rgba[idx+1]));
            const int db=std::abs(int(a.rgba[idx+2])-int(b.rgba[idx+2]));
            if(dr+dg+db>threshold)++total;
        }
    return total;
}
}
int main(int argc,char** argv) {
    if(argc!=3)return 2;
    const HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"NorthStar ADS Weapon GPU Acceptance";
    if(!RegisterClassW(&wc))return 3;
    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,L"NorthStar pistol GPU QA",
         WS_OVERLAPPEDWINDOW,50,50,960,640,nullptr,nullptr,instance,nullptr);
    if(!hwnd)return 4;
    ShowWindow(hwnd,SW_SHOW);UpdateWindow(hwnd);
    int code=0;
    try {
        Viewport viewport(hwnd,false);
        viewport.set_asset_sources(argv[1],{}, {},argv[2]);
        viewport.set_detail_level("cinematic");
        Scene scene;scene.version=3;scene.name="ADS pistol live GPU QA";
        SceneObject character{};
        character.name="SkeletalMesh";
        character.node.id=1;
        character.node.visible=true;
        character.node.asset="characters/abby/models/abby.ydd";
        character.node.collision=false;
        character.position={0.f,0.f,0.f};
        character.size=1.f;character.color=0xffffff;
        scene.objects.push_back(character);
        SceneObject pistol{};
        pistol.name="Pistol";
        pistol.node.id=2;
        pistol.node.parent=1;
        pistol.node.visible=true;
        pistol.node.collision=false;
        pistol.node.asset="models/weapon/pistol/pistol.ydd";
        pistol.position={10000.f,0.f,10000.f}; // stale original spawn cell
        pistol.size=1.f;pistol.color=0xffffff;
        scene.objects.push_back(pistol);
        scene.components.push_back({1,"engine.model.animation",1,
          "characters/abby/animations/mm-explore.ycd@abby-mm-explore-idle"});
        scene.components.push_back({2,"engine.model.bone_attachment",1,
          "1 r_hand_prop_attachment 0 0 0 0 0 0 camera_forward"});
        scene.components.push_back({1,"engine.model.weapon_grip",1,"pistol"});
        scene.components.push_back({1,"engine.model.visual_mode",1,
          "first_person_body 0.52 0.115 0 0.063 ads 0 0 normal"});
        CameraPose camera{};
        camera.position={0.f,1.62f,.22f};
        camera.fov_y_degrees=65.f;
        camera.near_plane=.02f;
        camera.far_plane=1500.f;
        require(!viewport.renderer_provider_name().empty(),
                "No native renderer selected");
        // Warm up asynchronous source decoding and GPU skin uploads.
        bool ready=false;
        for(int i=0;i<170;++i) {
            viewport.draw(scene,-2,false,nullptr,nullptr,false,&camera,nullptr,false);
            if(viewport.asset_stats().native_meshes>=2 && i>10) {
                ready=true;break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        require(ready,"Abby and pistol real YDD failed to reach the GPU");
        std::cout<<"[ADS GPU] provider="<<viewport.renderer_provider_name()
                 <<" ready=2 native meshes\n";
        std::size_t minimum=SIZE_MAX, minimumLow=SIZE_MAX, samples=0;
        // Every pose has an actual GPU on/off comparison. Use paused
        // sampling to freeze YCD and time-dependent animation between images.
        for(int phase=0;phase<2;++phase) {
            for(int shot=0;shot<12;++shot) {
                // Real YCD locomotion transitions under repeated shot recoil.
                viewport.set_scene_animation_override(1,
                    shot%4<2?
                        "characters/abby/animations/mm-explore.ycd@abby-mm-explore-idle":
                        "characters/abby/animations/mm-explore.ycd@abby-mm-explore-walk-loop-fw",1.f);
                const bool reloading=shot%4==3;
                const char* gun_clip=reloading?"p-reload":(shot%4==2?"idle":"p-fire");
                viewport.set_scene_animation_override(2,
                    std::string("animations/weapon/pistol/military-pistol.ycd@")+gun_clip,1.f);
                scene.components[1].payload=reloading?
                    "1 r_hand_prop_attachment 0 0 0 -107.270 50.242 124.884 socket":
                    "1 r_hand_prop_attachment 0 0 0 0 0 0 camera_forward";
                for(int angle=0;angle<5;++angle) {
                    const float yaw=(float((shot*7+angle*3)%17)-8.f)*.18f;
                    const float pitch=(float((shot*5+angle*7)%15)-7.f)*.19f;
                    camera.yaw=yaw;camera.pitch=pitch;
                    const bool ads=!reloading && (phase==0 || angle%2==0);
                    const bool recoil=!reloading && shot%3!=0;
                    scene.components.back().payload=
                        std::string("first_person_body 0.52 0.115 0 0.063 ")+
                        (ads?"ads ":"ready ")+
                        (recoil?"0.025 0.56 ":"0 0 ")+
                        (reloading?"reload":"normal");
                    // Equivalent recoil/settle phases of a sustained 5Hz
                    // sequence; no entity recreation or scene reload.
                    viewport.draw(scene,-2,false,nullptr,nullptr,false,&camera,nullptr,false);
                    auto with_weapon=capture(viewport,scene,camera,true);
                    if(shot==0 && ((phase==0 && angle==0) ||
                                    (phase==1 && angle==1))) {
                        const auto path=std::filesystem::path("out/build")/
                            ("pistol_"+viewport.renderer_provider_name()+
                                (phase==0?"_ads":"_hip")+".ppm");
                        std::ofstream image(path,std::ios::binary);
                        image<<"P6\n"<<with_weapon.width<<" "<<with_weapon.height<<"\n255\n";
                        for(std::size_t i=0;i<with_weapon.rgba.size();i+=4)
                            image.write(reinterpret_cast<char const*>(
                                with_weapon.rgba.data()+i),3);
                    }
                    const auto socket=viewport.attached_local_point(2,{0.f,0.f,0.f},&camera);
                    scene.objects[1].node.visible=false;
                    auto without_weapon=capture(viewport,scene,camera,true);
                    scene.objects[1].node.visible=true;
                    const auto pixels=difference(with_weapon,without_weapon);
                    const auto lowContrastPixels=difference(with_weapon,without_weapon,12);
                    minimum=std::min(minimum,pixels);
                    minimumLow=std::min(minimumLow,lowContrastPixels);
                    ++samples;
                    std::cout<<"[ADS GPU] phase="<<phase<<" shot="<<shot
                             <<" yaw="<<yaw<<" pitch="<<pitch
                             <<" ads="<<ads<<" recoil="<<recoil
                             <<" pistol_pixels="<<pixels
                             <<" low_contrast_pixels="<<lowContrastPixels
                             <<" socket="<<(socket?std::to_string(socket->x)+","+std::to_string(socket->y)+","+std::to_string(socket->z):"missing")<<"\n";
                    require(lowContrastPixels>=500,
                            "Pistol disappeared in actual GPU frame");
                }
            }
        }
        std::cout<<"[ADS GPU] PASS backend="<<viewport.renderer_provider_name()
                 <<" samples="<<samples<<" min_pistol_pixels="<<minimum
                 <<" min_low_contrast_pixels="<<minimumLow<<"\n";
    }catch(std::exception const& e) {
        std::cerr<<"[ADS GPU] FAIL "<<e.what()<<"\n";
        code=5;
    }
    DestroyWindow(hwnd);UnregisterClassW(wc.lpszClassName,instance);
    return code;
}
