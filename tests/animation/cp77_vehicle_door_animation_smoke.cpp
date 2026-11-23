// Source-exact RED4 vehicle GLB -> native YMT/YCD CPU acceptance.
// Not a GPU door-visual or RED4 physics parity claim.
#include <northstarcpp/skeleton.hpp>
#include <northstarcpp/assets.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        northstarcpp::AssetManager assets;
        assets.mount_directory("",argv[1]);
        struct Vehicle {char const* slug;std::size_t joints;
            std::vector<char const*> clips;};
        std::array<Vehicle,2> variants{{
            {"mahir_mt28",54,{"door_front_right","window_front_right"}},
            {"mahir_supron",50,{"door_front_left","door_front_right",
                "door_back_left","door_back_right","window_front_left",
                "window_front_right","window_back_left","window_back_right",
                "hood","fuelport","trunk_left","trunk_right"}}
        }};
        unsigned tested=0;
        for(auto const& v:variants) {
            auto skeleton=std::string("models/")+v.slug+"/red4_deformation.ymt";
            auto rig=northstarcpp::load_skeleton(assets,skeleton);
            if(rig.joints.size()!=v.joints || rig.inverse_bind.size()!=v.joints)
                throw std::runtime_error("Original vehicle skeleton invalid");
            for(auto const* name:v.clips) {
                auto path=std::string("animations/vehicles/")+v.slug+"/"+name+".ycd";
                auto clips=northstarcpp::load_skeletal_clips(assets,path,{name},rig);
                if(clips.size()!=1 || clips.front().frames<3 ||
                   clips.front().joints.size()!=v.joints)
                    throw std::runtime_error("Native RED4 clip invalid: "+path);
                northstarcpp::SkeletonPose pose(rig);
                std::vector<float> initial;
                bool moved=false;
                for(float at:{0.f,.2f,.5f,.8f,1.f}) {
                    pose.sample(rig,clips.front(),at,false);
                    if(pose.palette().size()!=v.joints)
                        throw std::runtime_error("RED4 palette size invalid");
                    std::vector<float> current;
                    for(auto const& m:pose.palette())
                        for(auto const& row:m.elements)
                            for(float value:row) {
                                if(!std::isfinite(value))
                                    throw std::runtime_error("Nonfinite RED4 pose");
                                current.push_back(value);
                            }
                    if(!initial.empty()) {
                        for(std::size_t i=0;i<initial.size();++i)
                            if(std::abs(initial[i]-current[i])>1e-4f)
                                moved=true;
                    } else initial=current;
                }
                if(!moved)throw std::runtime_error("Static source clip: "+path);
                ++tested;
            }
        }
        if(tested!=14)throw std::runtime_error("Missing original vehicle clips");
        std::cout<<"RED4 vehicle YMT/YCD CPU pose sampler PASS "<<tested<<" clips\n";
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<"RED4 vehicle animation failed: "<<e.what()<<"\n";
        return 1;
    }
}
