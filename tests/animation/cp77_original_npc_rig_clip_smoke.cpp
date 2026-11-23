// CPU acceptance: authentic RED4 71-joint rigs and original animation samples
// load directly through NorthStar Engine's production NEF8/YMT/YCD runtime.
// Does not claim character mesh skinning, material, or GPU visual parity.
#include <northstarcpp/skeleton.hpp>
#include <northstarcpp/assets.hpp>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc,char** argv) {
    if(argc != 2) return 2;
    try {
        northstarcpp::AssetManager assets;
        assets.mount_directory("",argv[1]);
        struct SourceClip {
            char const* rig;
            char const* name;
            std::uint32_t frames;
        };
        constexpr SourceClip source[] = {
            {"man_base","idle_to_walk_045",63},
            {"man_base","walk_0__talk__neutral_back__01",94},
            {"man_base","walk_0__talk__neutral_right__01",94},
            {"man_base","walk_haughty_stop",58},
            {"man_base","walk_dance_headphones_06",159},
            {"woman_base","walk_0__talk__neutral_back__01",94},
            {"woman_base","walk_0__talk__neutral_right__01",94},
            {"man_big","walk_0__talk__neutral_back__01",94},
            {"man_big","walk_0__talk__neutral_right__01",94},
        };
        unsigned checked=0;
        for(char const* rig_name: {"man_base","woman_base","man_big"}) {
            auto const path=std::string("characters/cp77/rigs/")+
                rig_name+".ymt";
            auto rig=northstarcpp::load_skeleton(assets,path);
            if(rig.joints.size()!=71 ||
               rig.inverse_bind.size()!=71 ||
               !rig.humanoid.valid)
                throw std::runtime_error("Native RED4 rig or humanoid mapping failed: "+path);
            for(std::size_t i=0;i<rig.joints.size();++i)
                if(rig.joint_index(rig.joints[i].name)!=i)
                    throw std::runtime_error("RED4 source bone identities changed: "+path);
            for(auto const& clip:source) {
                if(std::string(clip.rig)!=rig_name)continue;
                auto const ref=std::string("animations/cp77/")+
                    rig_name+"/"+clip.name+".ycd";
                auto clips=northstarcpp::load_skeletal_clips(assets,ref,{clip.name},rig);
                if(clips.size()!=1 || clips.front().frames!=clip.frames ||
                   clips.front().joints.size()!=71)
                    throw std::runtime_error("Native RED4 YCD clip playback structure failed: "+ref);
                northstarcpp::SkeletonPose pose(rig);
                for(float at:{0.f,0.2f,0.5f,1.0f}) {
                    pose.sample(rig,clips.front(),at,false);
                    if(pose.palette().size()!=71)
                        throw std::runtime_error("RED4 skinning palette count mismatch");
                    for(auto const& m:pose.palette())
                        for(auto const& row:m.elements)
                            for(float value:row)
                                if(!std::isfinite(value))
                                    throw std::runtime_error("Nonfinite RED4 animation palette: "+ref);
                }
                ++checked;
            }
        }
        if(checked!=9)
            throw std::runtime_error("RED4 source animation clips missing");
        std::cout<<"CP77 RED4 native YMT/YCD CPU pose sampling PASS: "
                 <<checked<<" clips, 3 rigs, 71 joints each\n";
        return 0;
    } catch(std::exception const& error) {
        std::cerr<<"CP77 RED4 native rig/animation FAILURE: "<<error.what()<<"\n";
        return 1;
    }
}
