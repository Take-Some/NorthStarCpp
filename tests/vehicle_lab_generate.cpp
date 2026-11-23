// Deterministic NEF8 Scene V3 authoring fixture for Vehicle Systems Test Lab.
// Separate from Night City. Use generated binary, never hand-author NEF8.
#include <northstarcpp/scene.hpp>
#include <northstarcpp/player_blueprint_factory.hpp>
#include <northstarcpp/collision_authoring.hpp>
#include <filesystem>
#include <iostream>
#include <string>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace northstarcpp;
int main(int argc,char** argv) {
    try {
        if(argc!=2)throw std::invalid_argument("Usage: vehicle_lab_generate output/main.nscn");
        Scene scene;
        scene.version=3;
        scene.name="NorthStar Vehicle Systems Test Lab";
        scene.streaming={105.f,155.f,1.2f,3u,2u};
        scene.layers={{"Track",true},{"Markings",true},
                      {"Vehicles",true},{"Training",true},{"Dynamic",true}};
        scene.cells={
            {"JunctionZone",{-50.f,-10.f,48.f},{50.f,18.f,138.f},false},
            {"LaneZone",{-50.f,-10.f,138.f},{50.f,18.f,228.f},false},
            {"ImpactZone",{-50.f,-10.f,228.f},{50.f,18.f,380.f},false}
        };
        scene.volumes={
            {"IntersectionArrival",SceneVolume::Shape::box,{-9.f,-1.f,61.f},
              {9.f,7.f,88.f},0.f,"vehicle_test_signal",true},
            {"LaneChangeZone",SceneVolume::Shape::box,{-9.f,-1.f,180.f},
              {9.f,7.f,221.f},0.f,"vehicle_test_lane",true},
            {"ImpactZoneGate",SceneVolume::Shape::box,{-9.f,-1.f,254.f},
              {9.f,7.f,309.f},0.f,"vehicle_test_damage",true}
        };
        std::uint64_t next=100;
        auto add=[&](std::string name,Vector3 position,float size,
                     std::uint32_t color,std::string layer,bool collision,
                     float mass=0.f,std::uint64_t parent=0,
                     Vector3 scale={1.f,1.f,1.f},std::string cell={},
                     std::string asset={}) {
            SceneObject o;
            o.name=std::move(name);
            o.position=position;
            o.size=size;
            o.color=color;
            o.mass=mass;
            o.node.id=next++;
            o.node.parent=parent;
            o.node.layer=std::move(layer);
            o.node.cell=std::move(cell);
            o.node.scale=scale;
            o.node.asset=std::move(asset);
            o.node.collision=collision;
            scene.objects.push_back(o);
            return o.node.id;
        };
        // All blacktop and road markings are render-only; Jolt provides
        // an infinite physical plane at y=0 for predictable wheel contact.
        // Continuous GTA-textured grass terrain behind every paved section.
        // The centre track is flat; hills rise outside the driving corridor.
        add("TERRAIN / uninterrupted landscape",{0.f,-.16f,150.f},
            1.f,0xffffffu,"Track",false,0.f,0,{1.f,1.f,1.f},"",
            "models/vehicle_lab/grass_hills.ydr");
        for(int z=-42;z<=354;z+=6) {
            std::string cell;
            if(z>=228)cell="ImpactZone";
            else if(z>=138)cell="LaneZone";
            else if(z>=48)cell="JunctionZone";
            for(int x=-12;x<=12;x+=6) {
                auto const curb=(x==-12||x==12);
                add("TRACK / "+std::to_string(x)+"/"+std::to_string(z),
                    {float(x),.035f,float(z)},6.f,
                    0xffffffu,"Track",false,0.f,0,
                    {1.f,1.f,1.f},cell,
                    curb?"models/vehicle_lab/pavement_tile.ydr":
                         "models/vehicle_lab/asphalt_tile.ydr");
            }
            if(z%18==0) {
                add("CENTERLINE / "+std::to_string(z),
                    {0.f,.065f,float(z)},1.f,
                    0xffffffu,"Markings",false,0.f,0,
                    {.16f,1.f,3.1f},cell,
                    "models/vehicle_lab/yellow_marking.ydr");
            }
        }
        // Cross-road and pedestrian crossing at controlled junction.
        for(int x=-78;x<=78;x+=6) {
            for(int z:{72,78,84}){
                add("CROSSROAD / "+std::to_string(x)+"/"+std::to_string(z),
                    {float(x),.04f,float(z)},6.f,
                    0xffffffu,"Track",false,0.f,0,
                    {1.f,1.f,1.f},"JunctionZone",
                    "models/vehicle_lab/asphalt_tile.ydr");
            }
        }
        for(int x=-9;x<=9;x+=3)
            add("ZEBRA / "+std::to_string(x),{float(x),.028f,71.f},
                .75f,0xd9e5e9u,"Markings",false,0.f,0,{3.2f,.18f,1.f});
        add("STOP LINE / LEFT",{-3.f,.035f,63.f},.35f,0xffffffu,
            "Markings",false,0.f,0,{16.f,.25f,1.f});
        add("STOP LINE / RIGHT",{3.f,.035f,63.f},.35f,0xffffffu,
            "Markings",false,0.f,0,{16.f,.25f,1.f});
        // ACTUAL GTA V traffic-light mesh geometry, imported locally from
        // x64h.rpf/levels/gta5/props/roadside/v_traffic_lights.rpf.
        // Original fragment geometry is split only along shader boundaries;
        // all positions/UVs/normals are preserved from the YFT export.
        // No home-made pole, arm, lens or head mesh is spawned.
        for(auto const* group:{"00_spec","01_default_spec",
                "02_emissivenight_geomnightonly","03_spec"}) {
            std::string const mesh="prop_traffic_01a_"+std::string(group);
            add("SIGNAL 1 / ORIGINAL / "+std::string(group),
                {12.6f,.78f,61.f},1.f,0xffffffu,
                "Training",false,0.f,0,{1.f,1.f,1.f},"JunctionZone",
                "models/vehicle_lab/"+mesh+".ydr");
        }
        add("SIGNAL 2 / ORIGINAL / prop_traffic_02a",
            {12.6f,.16f,90.f},1.f,0xffffffu,
            "Training",false,0.f,0,{1.f,1.f,1.f},"JunctionZone",
            "models/vehicle_lab/prop_traffic_02a_00_default.ydr");
        // Precisely the original GTA 24-triangle lens surface per colour,
        // extracted from YFT mesh faces (not procedurally generated disks).
        // Authored component is render-only; JunctionController determines
        // which source face copy emits light. Render snapshots never mutate
        // serialized scene, physics or the shared original traffic head.
        for(int signal:{1,2}) {
            std::string const source=signal==1?
                "prop_traffic_01a":"prop_traffic_02a";
            Vector3 const origin=signal==1?
                Vector3{12.6f,.78f,61.f}:
                Vector3{12.6f,.16f,90.f};
            for(auto const* color:{"red","yellow","green"}) {
                auto const id=add("SIGNAL "+std::to_string(signal)+
                        " / GTA EMISSIVE / "+color,origin,1.f,0xffffffu,
                    "Training",false,0.f,0,{1.f,1.f,1.f},"JunctionZone",
                    "models/vehicle_lab/"+source+"_emissive_"+color+".ydr");
                scene.objects.back().node.visible=false;
                scene.components.push_back({id,
                    "northstar.vehicle.signal_lens",1,
                    std::to_string(signal)+" "+color});
            }
        }
        // Lane course and lane side reference bollards. Invisible to physics
        // except the deliberate low obstacle and dynamic impact target.
        for(int z=185;z<=222;z+=12) {
            add("LANE GATE / "+std::to_string(z),
                {-9.5f,.02f,float(z)},.8f,0x42c7edu,"Training",false,
                0.f,0,{1.f,4.f,1.f},"LaneZone");
        }
        add("BRAKING BARRIER / VISUAL",{9.0f,1.5f,270.f},1.4f,
            0xf9aa39u,"Training",false);
        add("DYNAMIC IMPACT TARGET",{3.f,.2f,289.f},1.3f,
            0xea573eu,"Dynamic",true,160.f);
        for(int z:{162,164,166})
            add("ROAD BUMP / "+std::to_string(z),
                {-3.f,.02f,float(z)},.35f,0xffcc58u,
                "Markings",false,0.f,0,{16.f,.6f,2.4f},"LaneZone");
        // Chassis has a REAL 2.55 x 3.15 x 9.5 m authored collision box.
        // Visual body parts are collision-free children of one Jolt body.
        auto bus=add("QA MT28 BUS",{-3.f,.85f,-19.f},
                     2.15f,0x111318u,"Vehicles",true);
        auto box=collision_authoring::defaults(2.15f);
        box.shape=collision_authoring::Shape::Box;
        box.dimensions={2.55f,3.15f,9.5f};
        box.object_type=collision_authoring::ObjectType::Vehicle;
        box.preset="Vehicle";
        collision_authoring::assign(scene,bus,box);
        for(auto& obj:scene.objects)
            if(obj.node.id==bus)obj.node.visible=false;
        // Detailed mesh components already authored for the real MT28.
        // Physical chassis owns collision; each child only follows its pose.
        add("MT28 / real body",{-3.f,.85f,-19.f},1.f,0xffffffu,
            "Vehicles",false,0.f,bus,{1.f,1.f,1.f},"",
            "models/mahir_mt28/v_mahir_mt28_coach__ext01_body_01.ydr");
        add("MT28 / real chassis",{-3.f,.85f,-19.f},1.f,0xffffffu,
            "Vehicles",false,0.f,bus,{1.f,1.f,1.f},"",
            "models/mahir_mt28/v_mahir_mt28_coach__ext01_chassis_01.ydr");
        for(int n=0;n<8;++n)
            add("QA Bus Wheel "+std::to_string(n),
                {-3.f+(n>=4?1.f:-1.f),.55f,
                 -19.f+ (n%4==0?3.45f:n%4==1?2.4f:n%4==2?-2.47f:-3.45f)},
                1.f,0xffffffu,"Vehicles",false,0.f,bus,
                {1.f,1.f,1.f},"",
                n%4<2?
                    "models/mahir_mt28/v_mahir_mt28_coach__ext01_wheel_fl.ydr":
                    "models/mahir_mt28/v_mahir_mt28_coach__ext01_wheel_bl.ydr");
        add("QA Bus Door 0",{-4.26f,1.7f,-15.5f},1.f,
            0xffffffu,"Vehicles",false,0.f,bus,{1.f,1.f,1.f},"",
            "models/mahir_mt28/mt28_front_door_left.ydr");
        add("QA Bus Door 1",{-4.26f,1.7f,-16.75f},1.f,
            0xffffffu,"Vehicles",false,0.f,bus,{1.f,1.f,1.f},"",
            "models/mahir_mt28/mt28_front_door_right.ydr");
        // Traffic car / independent native Jolt body.
        auto car=add("QA FOLLOWER CAR",{3.f,.75f,15.f},1.45f,
                     0x2c6aebu,"Vehicles",true);
        auto small=collision_authoring::defaults(1.45f);
        small.shape=collision_authoring::Shape::Box;
        small.dimensions={1.9f,1.3f,4.1f};
        small.object_type=collision_authoring::ObjectType::Vehicle;
        small.preset="Vehicle";
        collision_authoring::assign(scene,car,small);
        for(auto& obj:scene.objects)
            if(obj.node.id==car)obj.node.visible=false;
        add("QA Car / detailed mesh",{3.f,.75f,15.f},1.f,0xffffffu,
            "Vehicles",false,0.f,car,{1.f,1.f,1.f},"",
            "models/mahir_supron/v_standard25_mahir_supron__ext01_body_01.ydr");
        for(int n=0;n<4;++n)
            add("QA Car Wheel "+std::to_string(n),
                {3.f+(n%2?.78f:-.78f),.45f,15.f+(n<2?1.25f:-1.25f)},
                1.f,0xffffffu,"Vehicles",false,0.f,car,
                {1.f,1.f,1.f},"",
                "models/mahir_supron/v_standard25_mahir_supron__ext01_wheel_fl_a_01.ydr");
        // First playable vehicle: distributable Scout 01 shared .nvehicle.
        // The Jolt chassis is the only collision owner; parts are visual.
        auto starter=add("PLAYER SCOUT 01",{-8.f,.75f,-28.f},1.45f,
                         0x2369a9u,"Vehicles",true);
        auto starter_box=collision_authoring::defaults(1.45f);
        starter_box.shape=collision_authoring::Shape::Box;
        starter_box.dimensions={1.93f,1.40f,4.3f};
        starter_box.object_type=collision_authoring::ObjectType::Vehicle;
        starter_box.preset="Vehicle";
        collision_authoring::assign(scene,starter,starter_box);
        scene.objects.back().node.visible=false;
        add("Scout 01 Body",{-8.f,.75f,-28.f},1.f,0xffffffu,
            "Vehicles",false,0.f,starter,{1.f,1.f,1.f},"",
            "models/vehicles/scout_01_body.ydr");
        for(int n=0;n<4;++n) {
            auto const left=n%2==0;
            auto const front=n<2;
            auto const name=std::string("Scout 01 Wheel ")+
                (front?(left?"FL":"FR"):(left?"RL":"RR"));
            add(name,{-8.f+(left?-.80f:.80f),.46f,
                      -28.f+(front?1.34f:-1.34f)},1.f,
                0xffffffu,"Vehicles",false,0.f,starter,
                {1.f,1.f,1.f},"",
                "models/vehicles/scout_01_wheel.ydr");
        }
        // Controller, separate Pawn, Motor, Camera, Mesh entities - canonical
        // Blueprint authoring including capsule collision and stable IDs.
        auto local=player_blueprint::create(scene,"QA Driver",
            {-8.f,.2f,-24.f},"characters/abby/models/abby.ydd",true);
        auto p1=player_blueprint::create(scene,"QA Passenger A",
            {-9.f,.2f,-17.f},"characters/abby/models/abby.ydd",false);
        auto p2=player_blueprint::create(scene,"QA Passenger B",
            {-9.f,.2f,-15.f},"characters/abby/models/abby.ydd",false);
        for(auto const id:{p1.pawn,p2.pawn})
            for(auto& object:scene.objects)
                if(object.node.id==id) {
                    object.node.visible=true;
                    object.color=id==p1.pawn?0x56da92u:0xb994e8u;
                }
        validate_scene(scene);
        fs::path const output=fs::u8path(argv[1]);
        fs::create_directories(output.parent_path());
        save_scene(scene,output);
        auto const loaded=load_scene(output);
        if(loaded.objects.size()!=scene.objects.size() ||
           loaded.components.size()!=scene.components.size() ||
           !scene_pawn::local_index(loaded))
            throw std::runtime_error("Scene NEF8 roundtrip or player failed");
        std::size_t gta_signals=0;
        for(auto const& object:loaded.objects) {
            if(object.name.rfind("SIGNAL ",0)!=0)continue;
            if(object.node.asset.rfind(
                    "models/vehicle_lab/prop_traffic_",0)!=0)
                throw std::runtime_error(
                    "Vehicle Lab contains a non-original traffic signal");
            ++gta_signals;
        }
        if(gta_signals!=11u)
            throw std::runtime_error(
                "Expected five original GTA model groups and six original lens meshes");
        std::size_t lens_bindings=0;
        for(auto const& component:loaded.components)
            if(component.type=="northstar.vehicle.signal_lens")
                ++lens_bindings;
        if(lens_bindings!=6u)
            throw std::runtime_error(
                "Expected two junction signals with three original emissive lenses each");
        std::cout<<"Vehicle Systems Test Lab generated: "<<loaded.objects.size()
                 <<" objects, "<<loaded.components.size()
                 <<" components, "<<loaded.cells.size()
                 <<" streaming cells; driver "<<local.pawn
                 <<" passengers "<<p1.pawn<<" "<<p2.pawn
                 <<" (world-static ground y=0)\n";
    }catch(std::exception const& e){
        std::cerr<<"Vehicle lab generate FAILED: "<<e.what()<<"\n";
        return 2;
    }
}
