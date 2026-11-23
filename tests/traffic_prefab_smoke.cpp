// Shared GTA traffic prefab acceptance: real engine VFS, Scene V3 parser,
// transactional placement, per-instance controllers, editable signal phases,
// and model/material resolution without any project-local asset copy.
#include "editor_prefab.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/scene.hpp>
#include "../engine/northstarcpp/modules/host/vehicle_signal_visual.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace northstarcpp;
namespace fs=std::filesystem;
static void require(bool good,std::string const& reason) {
    if(!good)throw std::runtime_error(reason);
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        fs::path const root=fs::u8path(argv[1]);
        auto const shared=root/"engine/northstarcpp/resources/sharedAssets";
        auto const sample=root/"../Projects/NorthStarFirstPersonPlatform";
        AssetStore assets;
        assets.mount_project_assets(sample,shared);
        for(auto const& variant:{"01a","02a"}) {
            std::string const name=std::string("prefabs/traffic/traffic_light_")+
                variant+".nprefab";
            auto const bytes=assets.read(name);
            require(!bytes.empty(),"Shared prefab not mounted: "+name);
            auto const prefab=parse_scene_data(
                std::string(bytes.begin(),bytes.end()));
            validate_scene(prefab);
            auto const expected=std::string(variant)=="01a"?8u:5u;
            require(prefab.version==3&&prefab.objects.size()==expected&&
                    prefab.components.size()==4u,
                    "Wrong original GTA prefab node/component count");
            require(prefab.objects[0].node.parent==0 &&
                    !prefab.objects[0].node.visible,
                    "Traffic prefab must have one invisible hierarchy root");
            std::size_t lens_count=0,body_count=0;
            for(auto const& o:prefab.objects) {
                if(o.node.id==prefab.objects[0].node.id)continue;
                require(o.node.parent==prefab.objects[0].node.id &&
                        !o.node.collision &&o.mass==0.f,
                        "Traffic mesh not owned by single non-colliding root");
                require(o.node.asset.find(
                    "models/vehicle_lab/prop_traffic_")==0u,
                    "Prefab links a procedural or project-local asset");
                auto const resolved=o.node.asset+"@"+
                    fs::u8path(o.node.asset).stem().u8string();
                auto resources=assets.load_drawable_resources(resolved);
                require(!resources.drawable.meshes.empty() &&
                        resources.materials.size()==1u,
                        "Shared GTA original mesh/material missing: "+resolved);
                if(o.node.visible) {
                    ++body_count;
                    require(!resources.textures.empty(),
                        "Original GTA texture dictionary missing: "+resolved);
                } else ++lens_count;
            }
            require(lens_count==3 && body_count==expected-4,
                "Missing one of three source-derived GTA lens fragments");
            require(prefab.components[0].type==
                    vehicle_traffic::visual::controller_component_type &&
                    vehicle_traffic::visual::prefab_signal(
                        prefab.components[0]).has_value(),
                    "Prefab controller is invalid");
            Scene scene;
            scene.name="Two independent GTA Traffic Prefab Instances";
            auto first=editor_tools::instantiate_prefab(scene,prefab,
                {10.f,0.f,20.f});
            auto second=editor_tools::instantiate_prefab(scene,prefab,
                {110.f,0.f,40.f});
            auto const first_root=scene.objects[first].node.id;
            auto const second_root=scene.objects[second].node.id;
            require(first_root!=second_root&&first_root!=0u&&second_root!=0u,
                "Editor prefab did not remap unique root IDs");
            vehicle_traffic::JunctionController junctions;
            require(vehicle_traffic::visual::ensure_signals(scene,junctions)==2u,
                "Two copied GTA signals did not register independent phases");
            require(junctions.contains(static_cast<std::uint32_t>(first_root))&&
                    junctions.contains(static_cast<std::uint32_t>(second_root)),
                    "Auto root signal IDs are not unique");
            auto const first_child=scene.objects[first+1].node.id;
            require(vehicle_traffic::visual::signal_id_for_entity(
                    scene,first_child)==first_root,
                    "Child cannot resolve instance-owned controller");
            auto visual=scene;
            auto const stats=vehicle_traffic::visual::apply(visual,junctions);
            require(stats.lit==2u&&stats.bindings==6u&&
                    !stats.invalid&&!stats.missing,
                    "GTA prefab render did not show one color per signal");
            // A runtime-only phase switch never persists lens visibility.
            junctions.set_manual(static_cast<std::uint32_t>(first_root),
                                 vehicle_traffic::SignalColor::red);
            junctions.set_manual(static_cast<std::uint32_t>(second_root),
                                 vehicle_traffic::SignalColor::yellow);
            visual=scene;
            require(vehicle_traffic::visual::apply(visual,junctions).lit==2u,
                    "Independent manual color override failed");
            for(auto const& o:scene.objects)
                if(o.name.find("Traffic Lens ")==0)
                    require(!o.node.visible,"Original prefab mutated by render pass");
            auto const roundtrip=parse_scene_v3(serialize_scene_v3(scene));
            require(roundtrip.components.size()==scene.components.size(),
                "Signal prefab components lost in Scene V3 serialization");
            for(auto const* project:{"AbbyPistolDemo","KaylaNightCity",
                                     "NorthStarFirstPersonPlatform"}) {
                AssetStore mounted;
                mounted.mount_project_assets(root.parent_path()/"Projects"/project,shared);
                require(mounted.read(name)==bytes,
                    "Other project cannot access identical shared prefab");
            }
            std::cout<<"PASS sharedAssets/"<<name
                     <<" nodes="<<prefab.objects.size()
                     <<" independently instanced=2 materials=textured"
                     <<" original-lenses=3\n";
        }
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"FAIL shared GTA traffic prefab: "<<e.what()<<'\n';
        return 1;
    }
}
