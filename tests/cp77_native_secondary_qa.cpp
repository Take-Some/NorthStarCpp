// Actual RED4-derived NEF8 garment sections against NorthStar XPBD.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/character_secondary_motion.hpp>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <tuple>
#include <vector>
using namespace northstarcpp;
namespace {
void check(bool value,char const* why){if(!value)throw std::runtime_error(why);}
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        AssetManager assets;
        assets.mount_directory("",argv[1]);
        struct Case {char const* path;bool simulate;bool hair;};
        Case const cases[]={
            {"Hair/cp77_female_buns",true,true},
            {"Hair/cp77_male_mohawk",true,true},
            {"UpperBody/cp77_female_short_tshirt",true,false},
            {"Outerwear/cp77_male_fleece_black",true,false},
            {"LowerBody/cp77_male_suit_pants",false,false},
            {"Footwear/cp77_female_velcro_boots",false,false},
        };
        for(auto const& item:cases) {
            auto const source=std::string("characters/wardrobe/")+item.path+".ydd";
            auto const resource=load_native_model_resource(assets,source);
            check(resource.has_skin(),"Missing source-backed native rig");
            auto const selected=character_secondary_motion_candidate(resource.mesh);
            check(selected==item.simulate,"Secondary-motion classifier mismatch");
            CharacterSecondaryMotion motion;
            CharacterSecondaryMotionConfig config;
            config.xpbd=true;
            config.simulation_cell_size=.055f;
            config.self_collision_budget=1500;
            motion.initialize(resource.mesh,config);
            auto const initial=motion.stats();
            check(motion.active()==item.simulate,"Wrong physical sections");
            if(item.simulate){
                check(initial.vertices>0 && initial.edges>0,
                    "No XPBD topology");
                check(item.hair?initial.hair_vertices>0 && initial.cloth_vertices==0:
                    initial.cloth_vertices>0 && initial.hair_vertices==0,
                    "Wrong hair/cloth classification");
                auto posed=resource.mesh;
                for(int step=0;step<5;++step) {
                    motion.step(posed,1.f/60.f,{.04f,0.f,0.f});
                    check(std::isfinite(motion.stats().max_offset),
                          "Hair/cloth solver generated non-finite displacement");
                }
            }
            std::cout<<"CP77_NATIVE_SECONDARY_PASS "<<item.path
                <<" active="<<motion.active()
                <<" hair="<<initial.hair_vertices
                <<" cloth="<<initial.cloth_vertices
                <<" edges="<<initial.edges<<"\n";
        }
        return 0;
    }catch(std::exception const& e){
        std::cerr<<"CP77_NATIVE_SECONDARY_FAIL "<<e.what()<<"\n";
        return 1;
    }
}
