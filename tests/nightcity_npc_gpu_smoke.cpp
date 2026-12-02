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
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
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
#include "cp77_gpu_head_look.inc"
int main(int argc,char** argv) {
    if(argc!=4 && argc!=5 && argc!=6)return 2;
    const std::string slug=argc>=5?argv[4]:"ellie";
    const std::string garment=argc==6?argv[5]:"";
    const std::string capture_id=garment.empty()?slug:slug+"_"+garment;
    const bool diversity_young=garment=="male_diversity_young",diversity_older=garment=="male_diversity_older";
    const bool diversity=diversity_young||diversity_older;
    const bool hair_test=garment=="male_pompadour"||garment=="male_scavenger"||diversity;
    const bool fit_test=garment=="wardrobe_fit_qa";
    const bool female_bun=garment=="female_hair_corpo_bun",female_braids=garment=="female_hair_dual_braids";
    const bool wet_young=garment=="female_wetness_young",wet_middle=garment=="female_wetness_middle";
    const bool wetness=wet_young||wet_middle;
    const bool female_young=garment=="female_face_young"||female_bun||wet_young,female_middle=garment=="female_face_middle"||female_braids||wet_middle;
    const bool face_test=female_young||female_middle;
    // Named QA-only CP77 variants are allowed only when explicitly requested.
    // Never promote these candidates into ordinary NPC generation.
    const bool cp77_test=garment=="cp77_female_buns"||
        garment=="cp77_female_tshirt_green"||
        garment=="cp77_female_velcro_pink"||
        garment=="cp77_male_mohawk"||
        garment=="cp77_male_suit_pants_black"||
        garment=="cp77_male_fleece_black";
    const bool wardrobe=garment=="wardrobe_v2"||hair_test||fit_test||face_test||cp77_test;
    const bool male=slug=="male_urban_01_deformation_driven"||slug=="male_urban_01_coverage";
    const bool roads=slug=="female_corporate_01" ||
        slug=="female_casual_02" || slug=="female_streetworn_01" ||
        slug=="female_punk_01";
    if(!roads && !male && slug!="ellie" && slug!="isaac")return 2;
    std::string const base=male?"characters/humanoid/male_base/animations/":roads?
        "characters/humanoid/variants/female_urban_01/animations/" :
        "animations/npcs/"+slug+"_locomotion.ycd@";
    std::string const idle_clip=roads||male?base+"idle.ycd@idle":base+"npc-idle";
    std::string const walk_clip=roads||male?base+"walk.ycd@walk":base+"npc-walk";
    std::string const run_clip=roads||male?base+"run.ycd@run":std::string{};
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
        Viewport viewport(hwnd,std::getenv("NORTHSTARCPP_QA_WARP")!=nullptr);
        if(auto expected=std::getenv("NORTHSTARCPP_QA_EXPECT_PROVIDER"))
            require(viewport.renderer_provider_name()==expected,"Unexpected graphics provider");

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
        actor.name=male?"Male deformation QA":roads?"Living Roads "+slug:
            (slug=="ellie"?"NPC Ellie":"NPC Isaac");
        actor.node.id=slug=="ellie"?155u:156u;
        actor.node.visible=true;
        actor.node.collision=false;
        actor.node.asset=roads||male?
            "characters/humanoid/variants/"+slug+"/models/"+slug+".ydd" :
            "characters/"+slug+"/models/"+slug+".ydd";
        actor.position={0.f,0.f,0.f};
        actor.size=1.f;
        actor.color=0xffffff;
        scene.objects.push_back(actor);
        if(roads||male) {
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
        if(wardrobe){
            auto equip=[&](std::string const& slot,std::string const& path){
                const auto result=viewport.set_scene_appearance_slot(actor.node.id,actor.node.asset,slot,"characters/wardrobe/"+path+".ydd");
                require(result.find("_appearance/")!=std::string::npos,"Wardrobe GPU appearance");
            };
            if(male){
                equip("Head",diversity_young?"Head/male_head_young":diversity_older?"Head/male_head_older":"Head/male_coverage_head");
                equip("UpperBody","UpperBody/male_basic_tshirt");
                equip("LowerBody","LowerBody/male_coverage_lowerbody");
                equip("Footwear","Footwear/male_coverage_footwear");
                if(hair_test)equip("Hair",diversity_young?"Hair/male_pompadour_black_carbon":diversity_older?"Hair/male_scavenger_ginger_copper":"Hair/"+garment);
                else viewport.clear_scene_appearance_slot(actor.node.id,"Hair");
            }else{
                equip("Head",wet_young?"WetnessQA/female_head_young_wetness":wet_middle?"WetnessQA/female_head_middle_wetness":female_young?"Head/female_head_young_detail":female_middle?"Head/female_head_middle_detail":"Head/female_corporate_01_head");
                if(face_test&&std::getenv("NORTHSTARCPP_QA_FACE_UNOBSTRUCTED"))
                    viewport.clear_scene_appearance_slot(actor.node.id,"Hair");
                else equip("Hair",female_bun?"Hair/female_hair_corpo_bun":female_braids?"Hair/female_hair_dual_braids":"Hair/female_casual_02_hair");
                equip("UpperBody",face_test?"UpperBody/female_corporate_01_upperbody":fit_test?"CoverageQA/coverage_fit_female_corporate_01_inner__female_streetworn_01_outer":"UpperLayers/layer_female_casual_02_inner__female_corporate_01_outer");
                equip("LowerBody","LowerBody/female_punk_01_lowerbody");
                equip("Footwear","Footwear/female_streetworn_01_footwear");
                if(!face_test)equip("Accessories","Accessories/combo_goggles_nomad_necklace_valentino");
                else viewport.clear_scene_appearance_slot(actor.node.id,"Accessories");
            }
            if(cp77_test) {
                const auto category=garment=="cp77_female_buns"||
                    garment=="cp77_male_mohawk"?"Hair":
                    garment=="cp77_female_tshirt_green"?"UpperBody":
                    garment=="cp77_female_velcro_pink"?"Footwear":
                    garment=="cp77_male_suit_pants_black"?"LowerBody":"Outerwear";
                require((garment.find("cp77_male_")!=std::string::npos)==male,
                    "CP77 candidate gender does not match scene skeleton");
                // Outerwear is a wardrobe taxonomy category. Production
                // appearance composition currently exposes UpperBody, not
                // an independent Outerwear slot.
                auto const slot=std::string(category)=="Outerwear"?"UpperBody":category;
                equip(slot,std::string(category)+"/"+garment);
                std::cout<<"CP77_CANDIDATE_GPU "<<garment<<" category="<<category<<"\n";
            }
            std::cout<<"WARDROBE_VIEWPORT_REQUEST "<<slug<<"\n";
        }else if(!garment.empty()) {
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
        if(roads&&!wardrobe) {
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
        if(male)scene.components.push_back({actor.node.id,"northstar.character.deformation",1,"anatomical_corrective.v1"});
        CameraPose eye{};
        eye.position=roads||male?Vector3{0.f,1.05f,-2.65f}:
            Vector3{0.f,1.45f,-3.4f};
        eye.yaw=0.f;
        eye.pitch=0.f;
        eye.fov_y_degrees=roads||male?54.f:65.f;
        const bool crowd_qa=std::getenv("NORTHSTARCPP_QA_CROWD_VIEWPORT")!=nullptr;
        const unsigned crowd_count=crowd_qa&&std::getenv("NORTHSTARCPP_QA_CROWD_COUNT")?unsigned(std::stoul(std::getenv("NORTHSTARCPP_QA_CROWD_COUNT"))):8u;
        if(crowd_qa){
            require(crowd_count>=2&&crowd_count<=100,"Crowd count");
            require(roads&&!wardrobe,"Crowd QA requires native female variant");
            // A wider fixture keeps every row inside the camera frustum.
            // Still shared original assets, not a diverse production crowd.
            const bool timestamp_qa=std::getenv("NORTHSTARCPP_QA_CROWD_TIMESTAMPS")!=nullptr;
            const unsigned columns=timestamp_qa?10u:4u;
            auto position=[&](unsigned k){return Vector3{
                (float(k%columns)-float(columns-1)*.5f)*1.35f,0.f,1.8f*float(k/columns)};};
            scene.objects.front().position=position(0);
            for(unsigned k=1;k<crowd_count;++k){
                auto npc=actor;npc.node.id=actor.node.id+k;
                npc.position=position(k);
                scene.objects.push_back(npc);
                scene.components.push_back({npc.node.id,"engine.model.animation",1,walk_clip});
            }
            eye.position=timestamp_qa?Vector3{0.f,2.0f,-14.f}:Vector3{0.f,1.7f,-5.2f};
            eye.fov_y_degrees=60.f;
        }
        Viewport::CapturedFrame idle{},walk{};
        std::vector<double> draw_ms;
        auto draw=[&] {
            auto start=std::chrono::steady_clock::now();
            viewport.draw(scene,-2,false,nullptr,nullptr,false,&eye,
                          nullptr,false);
            draw_ms.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
        };
        bool ready=false;
        const int warmup_frames=std::getenv("NORTHSTARCPP_QA_CHARACTER_SHADING")?600:145;
        for(int i=0;i<warmup_frames;++i) {
            draw();
            if(viewport.asset_stats().native_meshes>0) {
                ready=true;
                if(i>8)break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
        }
        require(ready,"Actual Ellie YDD did not stream into GPU viewport");
        if(crowd_qa){
            for(unsigned k=0;k<crowd_count;++k)viewport.set_scene_animation_override(actor.node.id+k,walk_clip,1.f);
            const bool timestamps=std::getenv("NORTHSTARCPP_QA_CROWD_TIMESTAMPS")!=nullptr;
            for(unsigned f=0;f<8;++f) {
                if(timestamps && f==7)
                    require(viewport.request_scene_frame_capture(),
                            "Cannot fence the final timing warmup frame");
                draw();
            }
            uint64_t previous_gpu_serial=0;
            if(timestamps) {
                // Complete the final warmup submission without adding a
                // draw to the measured window. A cached older sample must
                // never become the first measured frame's baseline.
                const auto deadline=std::chrono::steady_clock::now()+
                    std::chrono::seconds(10);
                auto warmup=viewport.read_scene_frame_capture();
                while(!warmup && std::chrono::steady_clock::now()<deadline) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    warmup=viewport.read_scene_frame_capture();
                }
                require(warmup.has_value(),"Final timing warmup did not complete");
                auto complete=viewport.resident_gpu_timing();
                require(complete && complete->active_instances==crowd_count &&
                        complete->frame_serial,
                        "Missing completed warmup timestamp baseline");
                previous_gpu_serial=complete->frame_serial;
            }
            auto before=viewport.resident_deformation_stats();
            draw_ms.clear();
            std::vector<double> gpu_total,gpu_opaque,gpu_deferred,gpu_postfx,gpu_compute;
            for(unsigned f=0;f<20;++f){
                draw();
                if(timestamps){
                    auto compute=viewport.resident_gpu_timing();
                    // The production callback polls the latest completed
                    // submission. The previous serial is fully completed
                    // and exactly one draw follows it, so an advancing serial
                    // must belong to this measured draw, not a warmup frame.
                    const auto timing_deadline=std::chrono::steady_clock::now()+
                        std::chrono::seconds(10);
                    while((!compute || compute->frame_serial<=previous_gpu_serial) &&
                          std::chrono::steady_clock::now()<timing_deadline) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        compute=viewport.resident_gpu_timing();
                    }
                    require(compute&&compute->active_instances==crowd_count&&compute->frame_serial>previous_gpu_serial,
                            "Missing or stale resident compute timestamp");
                    previous_gpu_serial=compute->frame_serial;gpu_compute.push_back(compute->compute_gpu_ms);
                    auto timing=viewport.gpu_frame_timing();
                    require(timing&&timing->total_gpu_ms>0,"Missing GPU timestamp sample");
                    require(std::abs(timing->total_gpu_ms-compute->total_gpu_ms)<1.e-6,
                            "Resident and general timing came from different GPU frames");
                    gpu_total.push_back(timing->total_gpu_ms);gpu_opaque.push_back(timing->opaque_gpu_ms);
                    gpu_deferred.push_back(timing->deferred_gpu_ms);gpu_postfx.push_back(timing->postfx_gpu_ms);
                }
            }
            if(timestamps){
                auto percentile=[](std::vector<double>& v,size_t i){std::sort(v.begin(),v.end());return v.at(i);};
                std::cout<<"CROWD_GPU_TIMING actors="<<crowd_count<<" samples="<<gpu_total.size()
                    <<" gpu_total_p50_ms="<<percentile(gpu_total,10)<<" gpu_total_p95_ms="<<percentile(gpu_total,18)
                    <<" gpu_compute_p50_ms="<<percentile(gpu_compute,10)<<" gpu_compute_p95_ms="<<percentile(gpu_compute,18)
                    <<" gpu_opaque_p50_ms="<<percentile(gpu_opaque,10)
                    <<" gpu_deferred_p50_ms="<<percentile(gpu_deferred,10)
                    <<" gpu_postfx_p50_ms="<<percentile(gpu_postfx,10)<<"\n";
            }
            auto after=viewport.resident_deformation_stats();
            if(std::getenv("NORTHSTARCPP_QA_REQUIRE_INDEXED_SKIN")){
                require(before&&after,"Missing resident counters");
                require(after->active_instances==crowd_count,"Crowd resident instance count");
                require(after->mesh_uploads==before->mesh_uploads&&after->source_upload_bytes==before->source_upload_bytes,"Repeated source upload");
                require(after->deformed_upload_bytes==before->deformed_upload_bytes,"CPU deformed upload");
                require(after->compute_dispatches-before->compute_dispatches==uint64_t(crowd_count)*20*(((std::getenv("NORTHSTARCPP_EXPERIMENTAL_VULKAN_XPBD")&&viewport.renderer_provider_name()=="vulkan")||(std::getenv("NORTHSTARCPP_EXPERIMENTAL_D3D12_XPBD")&&viewport.renderer_provider_name()=="d3d12"))?4:viewport.renderer_provider_name()=="Direct3D 11"?1:2),"Unexpected compute count");
            }
            if(before&&after)std::cout<<"CROWD_RESIDENCY actors="<<crowd_count<<" instances="<<after->active_instances
                <<" resident_meshes="<<after->resident_meshes<<" source_bytes="<<after->source_upload_bytes-before->source_upload_bytes
                <<" palette_bytes="<<after->palette_upload_bytes-before->palette_upload_bytes
                <<" deformed_bytes="<<after->deformed_upload_bytes-before->deformed_upload_bytes
                <<" dispatches="<<after->compute_dispatches-before->compute_dispatches<<" draws="<<after->indexed_draws-before->indexed_draws<<"\n";
            std::sort(draw_ms.begin(),draw_ms.end());
            std::cout<<"CROWD_VIEWPORT_PASS actors="<<crowd_count<<" samples=20 provider="<<viewport.renderer_provider_name()
                     <<" legacy="<<(std::getenv("NORTHSTARCPP_QA_LEGACY_CROWD_SECONDARY")?1:0)
                     <<" wall_p50_ms="<<draw_ms[10]<<" wall_p95_ms="<<draw_ms[19]<<"\n";
            DestroyWindow(hwnd);
            return 0;
        }
        auto resident_before=viewport.resident_deformation_stats();
        if(std::getenv("NORTHSTARCPP_QA_REQUIRE_INDEXED_SKIN")){
            require(resident_before&&resident_before->active_instances==1&&resident_before->mesh_uploads==1,
                    "Indexed resident skin did not activate for composed NPC");
        }
        if(male&&std::getenv("NORTHSTARCPP_QA_REQUIRE_GPU_RESIDENT")){
            require(resident_before.has_value(),"Missing production deformation API");
            require(resident_before->active_instances==1&&resident_before->mesh_uploads==1,
                "Production resident path not active");
        }
        viewport.set_scene_animation_override(actor.node.id,
            idle_clip,1.f);
        if(wetness)require((viewport.renderer_provider_name()=="Direct3D 11"||
                viewport.renderer_provider_name()=="d3d12"||viewport.renderer_provider_name()=="vulkan")&&
                std::getenv("NORTHSTARCPP_EXPERIMENTAL_EYE_WETNESS")&&
                std::getenv("NORTHSTARCPP_EXPERIMENTAL_CHARACTER_SHADING"),
                "Wetness QA requires experimental character shading");
        if(std::getenv("NORTHSTARCPP_QA_FIXED_CHARACTER_POSE")){
            require(face_test&&std::getenv("NORTHSTARCPP_QA_CHARACTER_SHADING"),"Fixed shading QA requires face fixture");
            eye.position={0.f,1.63f,-.72f};eye.fov_y_degrees=40.f;
            const auto out=std::filesystem::path(argv[3]);std::filesystem::create_directories(out);
            for(float angle:{0.f,45.f,90.f}){
                scene.objects.front().node.rotation.y=angle;
                for(int j=0;j<12;++j)draw();
                Viewport::CapturedFrame first{};
                for(int sample=0;sample<2;++sample){
                    require(viewport.request_scene_frame_capture(),"Fixed pose capture request");
                    draw();
                    std::this_thread::sleep_for(std::chrono::milliseconds(35));
                    auto frame=viewport.read_scene_frame_capture();
                    for(int wait=0;!frame&&wait<100;++wait){
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                        frame=viewport.read_scene_frame_capture();
                    }
                    require(frame.has_value(),"Fixed pose capture");
                    if(sample==0)first=*frame;
                    else {
                        const auto delta=changed(first,*frame);
                        require(delta==0,"Fixed pose photometric fixture is unstable");
                        std::cout<<"FIXED_POSE_REPEAT angle="<<angle<<" exact="<<(first.rgba==frame->rgba)<<" changed_pixels="<<delta<<"\n";
                    }
                    save_ppm(out/("pose_"+std::to_string(int(angle))+"_"+std::to_string(sample)+".ppm"),*frame);
                }
            }
            auto after=viewport.resident_deformation_stats();
            require(after&&resident_before&&after->active_instances==1&&
                    after->mesh_uploads==resident_before->mesh_uploads&&after->deformed_upload_bytes==0,
                    "Fixed pose lost resident path");
            std::cout<<"FIXED_CHARACTER_SHADING_PASS provider="<<viewport.renderer_provider_name()<<" seconds=.25\n";
            DestroyWindow(hwnd);return 0;
        }
        if(cp77_test && std::getenv("NORTHSTARCPP_QA_HEAD_LOOK")) {
            require(garment=="cp77_female_buns"||garment=="cp77_male_mohawk",
                    "Head look capture requires a CP77 hair model");
            run_cp77_head_gpu_qa(viewport,scene,eye,actor.node.id,
                                 std::filesystem::path(argv[3]),draw);
            DestroyWindow(hwnd);
            return 0;
        }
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
                for(int wait=0;!result&&wait<60;++wait){
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    result=viewport.read_scene_frame_capture();
                }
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
                    for(int wait=0;!data&&wait<60;++wait){
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                        data=viewport.read_scene_frame_capture();
                    }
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
        if(roads&&!garment.empty()&&!fit_test) {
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
        if(roads&&!garment.empty()&&!fit_test) {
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
        if(hair_test||face_test){
            eye.position={0.f,1.63f,-.72f};eye.fov_y_degrees=40.f;
            viewport.set_scene_animation_override(actor.node.id,idle_clip,1.f);
            for(auto angle:{0.f,45.f,90.f,180.f}){
                scene.objects.front().node.rotation.y=angle;
                for(int j=0;j<9;++j){
                    if(j==8)require(viewport.request_scene_frame_capture(),"Hair capture request");
                    draw();std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
                auto capture=viewport.read_scene_frame_capture();
                require(capture.has_value(),"Hair closeup capture");
                save_ppm(out/(capture_id+"_hair_"+std::to_string(int(angle))+".ppm"),*capture);
            }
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
        if(male&&std::getenv("NORTHSTARCPP_QA_REQUIRE_GPU_RESIDENT")){
            auto stats=viewport.resident_deformation_stats();
            require(stats.has_value()&&stats->active_instances==1,"Missing resident draw");
            require(stats->mesh_uploads==resident_before->mesh_uploads &&
                    stats->source_upload_bytes==resident_before->source_upload_bytes,
                    "Immutable geometry was reuploaded");
            require(stats->deformed_upload_bytes==0&&stats->palette_upload_bytes>resident_before->palette_upload_bytes&&
                    stats->indexed_draws>resident_before->indexed_draws&&stats->compute_dispatches>resident_before->compute_dispatches,
                    "Resident draw did not advance");
            if(slug=="male_urban_01_coverage"){
                auto const bytes=stats->palette_upload_bytes-resident_before->palette_upload_bytes;
                require(bytes%11968==0,"Unexpected palette upload stride");
                auto const frames=bytes/11968;
                if(auto count=std::getenv("NORTHSTARCPP_QA_DISPATCHES_PER_FRAME"))
                    require(stats->compute_dispatches-resident_before->compute_dispatches==frames*std::stoul(count),
                        "Deformation was repeated or skipped in a frame");
                if(auto count=std::getenv("NORTHSTARCPP_QA_DRAWS_PER_FRAME"))
                    require(stats->indexed_draws-resident_before->indexed_draws==frames*std::stoul(count),
                        "Pass reuse draw count mismatch");
            }
            std::cout<<"PRODUCTION_GPU_RESIDENT_PASS uploads="<<stats->mesh_uploads
                     <<" source_bytes="<<stats->source_upload_bytes<<" palette_bytes="<<stats->palette_upload_bytes
                     <<" deformed_bytes="<<stats->deformed_upload_bytes<<" dispatches="<<stats->compute_dispatches
                     <<" indexed_draws="<<stats->indexed_draws<<"\n";
        }
        if(male && draw_ms.size()>10){
            draw_ms.erase(draw_ms.begin(),draw_ms.begin()+10);
            std::sort(draw_ms.begin(),draw_ms.end());
            std::cout<<"VIEWPORT_DRAW_WALL_MS samples="<<draw_ms.size()
                     <<" p50="<<draw_ms[draw_ms.size()/2]
                     <<" p95="<<draw_ms[size_t(.95*(draw_ms.size()-1))]
                     <<" includes_present_and_capture=1\n";
        }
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
