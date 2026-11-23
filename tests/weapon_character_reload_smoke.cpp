// Native regression: pistol YCD keys the wrists without arm motion;
// actual arms while the handgun remains socket-attached. No test stubs/clips.
#include "../engine/northstarcpp/modules/viewport/viewport_skeletal_animation.hpp"
#include "../engine/northstarcpp/modules/viewport/viewport_frame_builder.hpp"
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/skeleton.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>
using namespace northstarcpp;
static void require(bool cond,char const* reason) {
    if(!cond)throw std::runtime_error(reason);
}
static std::vector<std::uint8_t> read(std::filesystem::path const& path) {
    std::ifstream file(path,std::ios::binary);
    if(!file)throw std::runtime_error("Cannot read native animation asset: "+path.string());
    return {(std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>()};
}
int main(int argc,char** argv) {
    try {
        if(argc!=3)throw std::invalid_argument(
            "Usage: weapon_character_reload_smoke ABBY_YMT PISTOL_YCD");
        if(!std::filesystem::exists(argv[1]) ||
           !std::filesystem::exists(argv[2])) {
            std::cout<<"SKIP: native character/weapon clips not installed\n";
            return 77;
        }
        auto const rig=load_skeleton_from_bytes(read(argv[1]));
        auto clips=load_skeletal_clips_from_bytes(
            read(argv[2]),{"p-reload"},rig);
        auto const& clip=clips.at(0);
        require(clip.frames==55 && std::abs(clip.sample_rate-30.f)<.01f,
            "Pistol reload timeline changed from 55 frames / 30 fps");
        require(!clip.loop,
            "The authored reload action must not loop");
        // All 62 tracks are keyed, but neither arm changes between frames.
        // The old test mistook moving chest joints for animated wrists.
        require(!viewport_detail::authored_reload_controls_hands(clip,rig),
            "Weapon-only YCD must not be accepted as authored character arm motion");
        for(auto const* bone:{"l_shoulder","r_shoulder",
                              "l_elbow","r_elbow","l_wrist","r_wrist",
                              "r_hand_prop_attachment"}) {
            auto const index=rig.joint_index(bone);
            require(index<rig.joints.size() &&
                std::find(clip.joints.begin(),clip.joints.end(),index)!=
                    clip.joints.end(),"Required arm/weapon socket key missing");
        }
        viewport_detail::FirstPersonVisual hip{};
        hip.full_body=true;
        require(!viewport_detail::first_person_arms_only(hip),
            "Ordinary full-body hip stance must not isolate hands");
        hip.weapon_reload=true;
        require(viewport_detail::first_person_arms_only(hip),
            "Weapon reload must preserve visibility of animated forearms");
        SkeletonPose pose(rig);
        auto const left=rig.joint_index("l_wrist");
        auto const right=rig.joint_index("r_wrist");
        auto wrist=[&](std::size_t id) {
            return pose.joints_world().at(id).transform_position({0.f,0.f,0.f});
        };
        pose.sample(rig,clip,0.f,false);
        auto const l0=wrist(left),r0=wrist(right);
        float max_left=0.f,max_right=0.f;
        for(float time:{.25f,.55f,.85f,1.20f,1.65f}) {
            pose.sample(rig,clip,time,false);
            auto const l=wrist(left),rr=wrist(right);
            max_left=std::max(max_left,(l-l0).magnitude());
            max_right=std::max(max_right,(rr-r0).magnitude());
        }
        require(max_left>.01f && max_right>.01f,
            "Authored reload does not move both character wrists");
        // Use Abby's real locomotion clip, not frame zero of the malformed
        // action clip, to preserve the complete anatomical base skeleton.
        auto const idle_path=std::filesystem::path(argv[1]).parent_path()
            .parent_path()/"animations"/"mm-explore.ycd";
        auto native_idle=load_skeletal_clips_from_bytes(
            read(idle_path),{"abby-mm-explore-idle"},rig);
        // Ensure action root and pelvis do not displace the base stance.
        SkeletonPose locomotion(rig);
        locomotion.sample(rig,native_idle.front(),0.f,false);
        auto const base=locomotion.local_transforms();
        // Real weapon-only YCD: validate procedural two-hand reload across
        // all 55 frames, independent of the bad spined track.
        std::vector<std::uint8_t> idle_keys(rig.joints.size(),0u);
        for(auto id:native_idle.front().joints)idle_keys[id]=1u;
        SkeletonPose ik_reload(rig);
        auto const idle_left=locomotion.joints_world()[left]
            .transform_position({0.f,0.f,0.f});
        auto const idle_right=locomotion.joints_world()[right]
            .transform_position({0.f,0.f,0.f});
        float ik_left_move=0.f,ik_right_move=0.f;
        std::size_t ik_solved_frames=0;
        const auto head=rig.joint_index("headb");
        const auto root=rig.joint_index("root");
        const auto ankle=rig.joint_index("l_ankle");
        for(std::uint32_t frame=0;frame<clip.frames;++frame) {
            ik_reload.set_local_transforms(rig,base,idle_keys);
            const float time=frame/clip.sample_rate;
            if(viewport_detail::apply_pistol_reload_pose(
                    rig,ik_reload,time,(clip.frames-1)/clip.sample_rate))
                ++ik_solved_frames;
            const auto& w=ik_reload.joints_world();
            const auto left_now=w[left].transform_position({0.f,0.f,0.f});
            const auto right_now=w[right].transform_position({0.f,0.f,0.f});
            const auto head_now=w[head].transform_position({0.f,0.f,0.f});
            const auto pelvis_now=w[root].transform_position({0.f,0.f,0.f});
            const auto pelvis_idle=locomotion.joints_world()[root]
                .transform_position({0.f,0.f,0.f});
            const auto foot_now=w[ankle].transform_position({0.f,0.f,0.f});
            const auto foot_idle=locomotion.joints_world()[ankle]
                .transform_position({0.f,0.f,0.f});
            require((pelvis_now-pelvis_idle).magnitude()<1.e-4f &&
                    (foot_now-foot_idle).magnitude()<1.e-4f,
                    "Pistol reload displaced the pelvis or foot");
            require(left_now.valid() && right_now.valid() &&
                    left_now.y<head_now.y+.03f &&
                    right_now.y<head_now.y+.03f,
                    "Pistol reload pushed wrist above the head");
            ik_left_move=std::max(ik_left_move,(left_now-idle_left).magnitude());
            ik_right_move=std::max(ik_right_move,(right_now-idle_right).magnitude());
            if(frame==0 || frame==clip.frames-1) {
                require((left_now-idle_left).magnitude()<.02f &&
                        (right_now-idle_right).magnitude()<.02f,
                        "Pistol action snaps at idle transition");
            }
        }
        std::cout<<"PROCEDURAL_RELOAD left_motion="<<ik_left_move
                 <<" right_motion="<<ik_right_move
                 <<" solved="<<ik_solved_frames<<"\n";
        require(ik_solved_frames>20 && ik_left_move>.08f &&
                ik_right_move>.08f,
                "Procedural pistol action failed to animate both hands");
        for(auto const* name:{"root","spineb","spinec","spined","neck","headb","l_clavicle","r_clavicle","l_shoulder","r_shoulder","l_elbow","r_elbow","l_wrist","r_wrist","r_hand_prop_attachment"}) {
            const auto id=rig.joint_index(name);
            if(id>=rig.joints.size())continue;
            auto const v=locomotion.joints_world()[id].transform_position({0,0,0});
            std::cout<<"IDLE_WORLD "<<name<<" "<<v.x<<" "<<v.y<<" "<<v.z<<"\n";
        }
        // The authored chest rotation is bounded on every frame.
        std::vector<JointTransform> composed;
        std::vector<std::uint8_t> composed_keys;
        // Regression for a retargeted YCD that carries a large absolute
        // translation on spine/head joints. The weapon action must never
        // move the torso below the pelvis, while wrist motion still plays.
        auto damaged=base;
        std::size_t axial_count=0;
        for(std::size_t i=0;i<rig.joints.size();++i) {
            auto const& name=rig.joints[i].name;
            if(name.rfind("spine",0)==0 || name.rfind("neck",0)==0 ||
               name.rfind("head",0)==0) {
                damaged[i].position.y-=3.f;
                ++axial_count;
            }
        }
        require(axial_count>0,"Canonical axial joints missing");
        damaged[right].position.x+=.125f;
        require(viewport_detail::compose_upper_body_reload(
            rig,base,damaged,composed,composed_keys,
            clip,&native_idle.front()),
            "Reload composition rejected corrupted action");
        for(std::size_t i=0;i<rig.joints.size();++i) {
            auto const& name=rig.joints[i].name;
            if(name.rfind("spine",0)==0 || name.rfind("neck",0)==0 ||
               name.rfind("head",0)==0) {
                require((composed[i].position-base[i].position).magnitude()<1.e-5f,
                    "Reload detached the chest/head from the locomotion skeleton");
            }
        }
        require(std::abs(composed[right].position.x-base[right].position.x)<1.e-5f,
            "Reload changed the wrist bone length with a bad action offset");
        bool checked_secondary=false;
        for(auto const& helper:rig.secondary_palette_constraints) {
            auto const unused=[&](SkeletalClip const& source) {
                return std::find(source.joints.begin(),source.joints.end(),
                    helper.bone)==source.joints.end();
            };
            if(unused(clip) && unused(native_idle.front())) {
                require(!composed_keys[helper.bone],
                    "Reload disabled an unkeyed skinning helper constraint");
                checked_secondary=true;
                break;
            }
        }
        require(checked_secondary,
            "Abby reload regression did not cover a secondary skinning helper");
        math::float3 first_left{},first_right{};
        float reload_left_motion=0.f,reload_right_motion=0.f;
        bool first_composed=true;
        // Verify every authored frame, including the extreme chest offsets
        // near the beginning and the complete animation->idle boundary.
        for(std::uint32_t frame=0;frame<clip.frames;++frame) {
            float const time=frame/clip.sample_rate;
            pose.sample(rig,clip,time,false);
            require(viewport_detail::compose_upper_body_reload(
                rig,base,pose.local_transforms(),composed,composed_keys,
                clip,&native_idle.front()),
                "Missing canonical spine in reload composition");
            for(std::size_t joint=0;joint<rig.joints.size();++joint) {
                require((composed[joint].position-base[joint].position).magnitude()<1e-5f,
                    "Reload changed a bone's anatomical translation");
            }
            for(auto const* bone:{"spineb","spinec","spined",
                                  "neck","heada","headb"}) {
                auto const id=rig.joint_index(bone);
                if(id>=rig.joints.size())continue;
                auto const& a=composed[id].rotation;
                auto const& b=base[id].rotation;
                auto const dot=std::clamp(std::abs(
                    a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w),0.f,1.f);
                require(2.f*std::acos(dot)<.526f,
                    "Reload bent the head/torso beyond the 30 degree limit");
            }
            pose.set_local_transforms(rig,composed,composed_keys);
            for(auto const* segment:{"spineb","spinec","spined",
                    "neck","headb","l_clavicle","r_clavicle",
                    "l_shoulder","r_shoulder","l_elbow","r_elbow",
                    "l_wrist","r_wrist"}) {
                auto const index=rig.joint_index(segment);
                require(index<rig.joints.size(),
                    "Canonical reload skeleton lost an anatomical joint");
                require((pose.local_transforms()[index].position-
                         base[index].position).magnitude()<1.e-5f,
                    "Skinning stage changed an anatomical bone length");
            }
            require(wrist(left).valid() && wrist(right).valid(),
                "Composed reload wrist position invalid");
            if(first_composed) {
                first_left=wrist(left);first_right=wrist(right);
                first_composed=false;
            } else {
                reload_left_motion=std::max(reload_left_motion,
                    (wrist(left)-first_left).magnitude());
                reload_right_motion=std::max(reload_right_motion,
                    (wrist(right)-first_right).magnitude());
            }
        }
        std::cout<<"RELOAD retarget wrist motion left="<<reload_left_motion
                 <<" right="<<reload_right_motion<<"\n";
        require(reload_left_motion>.02f && reload_right_motion>.02f,
            "Retargeted reload no longer moves both character hands");
        auto idle=clip;
        idle.name="idle";
        require(!viewport_detail::authored_reload_controls_hands(idle,rig),
            "Normal aiming must preserve weapon grip IK");
        std::cout<<"PASS: native Abby reload 55 frames / 1.8 s, "
                 <<"tracks="<<clip.joints.size()
                 <<" leftWristDelta="<<max_left
                 <<" rightWristDelta="<<max_right<<"\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"FAIL native character reload: "<<e.what()<<"\n";
        return 1;
    }
}
