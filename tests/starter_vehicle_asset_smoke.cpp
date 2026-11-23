// Regression for reusable Scout 01 .nvehicle assets, render bindings and catalog.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/editor_asset_catalog.hpp>
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/physics.hpp>
#include <northstarcpp/scene.hpp>
#include <algorithm>
#include "../engine/northstarcpp/modules/host/vehicle_rig_xml.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
using namespace northstarcpp;
using namespace northstarcpp::editor;
static void check(bool value,char const* reason) {
    if(!value)throw std::runtime_error(reason);
}
int main(int argc,char** argv) {
    try {
        check(argc==3,"Expected PROJECT_ROOT SHARED_ROOT");
        std::filesystem::path shared=std::filesystem::u8path(argv[2]);
        auto const relative="vehicles/scout_01.nvehicle";
        check(kind_from_extension(relative)==AssetKind::vehicle,
              "Content Browser did not classify nvehicle as a Vehicle");
        AssetCatalog catalog;
        catalog.scan(shared);
        auto const* entry=catalog.find(relative);
        check(entry && entry->kind==AssetKind::vehicle && !entry->directory,
              "Scout .nvehicle is not a catalogued asset");
        AssetStore store;
        store.mount_project_assets(argv[1],argv[2]);
        auto bytes=store.read(relative);
        auto rig=parse_vehicle_rig_xml(std::string_view(
            reinterpret_cast<char const*>(bytes.data()),bytes.size()));
        check(rig.identity && rig.identity->model=="Scout 01" &&
              rig.identity->vehicle_class=="car",
              "Scout identity incorrect");
        check(rig.contact_mode=="physics" && rig.setup.mass>900 &&
              rig.setup.mass<2400 && rig.wheels.size()==4 &&
              rig.seats.size()==4 && rig.seats.front().role==1,
              "Scout native suspension/seat setup incorrect");
        check(rig.visual_mesh=="models/vehicles/scout_01_body.ydr" &&
              rig.wheel_mesh=="models/vehicles/scout_01_wheel.ydr",
              "Vehicle visual resources are not authored in .nvehicle");
        for(auto const& path:{rig.visual_mesh,rig.wheel_mesh}) {
            auto entries=shared_assets::load_drawables(store,path);
            check(!entries.empty() && !entries.front().meshes.empty(),
                  "Vehicle visual model did not resolve through shared VFS");
            auto const& mesh=entries.front().meshes.front();
            check(mesh.vertices.size()>30 && mesh.indices.size()>60 &&
                  mesh.indices.size()%3==0,
                  "Vehicle visual has invalid geometry");
            for(auto const& vertex:mesh.vertices)
                for(auto coordinate:vertex.position)
                    check(std::isfinite(coordinate),"Nonfinite visual vertex");
        }
        // End-to-end Jolt 4-wheel propulsion in the authored test scene.
        auto scene=load_scene(std::filesystem::u8path(argv[1])/"main.nscn");
        auto found=std::find_if(scene.objects.begin(),scene.objects.end(),
            [](auto const& obj){return obj.name=="PLAYER SCOUT 01";});
        check(found!=scene.objects.end(),"Starter car not authored in scene");
        auto const index=static_cast<std::size_t>(found-scene.objects.begin());
        PhysicsScene physics(scene);
        check(physics.supports_native_vehicle(),
              "Configured physics provider lacks native Jolt vehicles");
        physics.create_native_vehicle(index,rig.view(),0.f);
        check(physics.native_vehicle_wheel_count(index)==4,
              "Jolt chassis created with wrong wheel count");
        // The controlled Pawn becomes a single physical passenger attached
        // to the chassis; the body must not chase the car with separate velocity.
        auto const driver=std::find_if(scene.objects.begin(),scene.objects.end(),
            [](auto const& obj){return obj.name=="QA Driver";});
        check(driver!=scene.objects.end() && driver->mass>0,
              "No dynamic controlled Pawn available for the driver");
        auto const pawn=static_cast<std::size_t>(driver-scene.objects.begin());
        check(physics.supports_vehicle_occupants(),
              "Jolt occupant-attachment capability is unavailable");
        auto const& seat=rig.seats.front();
        physics.attach_vehicle_occupant(index,pawn,
            {seat.position[0],seat.position[1],seat.position[2]},seat.yaw);
        check(physics.vehicle_occupant_attached(pawn),
              "Driver Pawn was not physically attached to Scout 01");
        physics.native_vehicle_controls(index,.85f,0.f,0.f);
        float fastest=0.f;
        unsigned contacts=0;
        for(int tick=0;tick<240;++tick) {
            physics.step(1.f/60.f,0.f,0.f);
            auto const pose=physics.native_vehicle_pose(index);
            auto const speed=std::hypot(pose.linear_velocity[0],
                                        pose.linear_velocity[2]);
            check(std::isfinite(speed) && std::isfinite(pose.y),
                  "Scout physics produced a non-finite chassis pose");
            fastest=std::max(fastest,speed);
            for(std::uint32_t w=0;w<4;++w)
                contacts+=physics.native_vehicle_wheel(index,w).in_contact;
        }
        check(contacts>0 && fastest>.3f,
              "Scout 01 failed to accelerate with native wheel contact");
        physics.native_vehicle_controls(index,0.f,0.f,1.f);
        for(int tick=0;tick<90;++tick)physics.step(1.f/60.f,0.f,0.f);
        auto const parked=physics.native_vehicle_pose(index);
        physics.exit_vehicle_occupant(
            pawn,{parked.x-2.8f,parked.y+0.45f,parked.z});
        check(!physics.vehicle_occupant_attached(pawn),
              "Driver remained in the car after safe Jolt egress");
        physics.destroy_native_vehicle(index);
        std::cout<<"Jolt Scout 01 drive PASS contacts="<<contacts
                 <<" max_mps="<<fastest<<"\n";
        bool rejected=false;
        try {
            (void)parse_vehicle_rig_xml(
                "<NorthStarVehicleRig version=\"4\" mass=\"1320\" "
                "yaw_inertia=\"2350\" center_of_mass_y=\"0\" "
                "engine_force=\"6000\" brake_force=\"17000\" "
                "aerodynamic_drag=\"0.4\" rolling_resistance=\"0.01\" "
                "abs=\"1\" tcs=\"1\" surface_friction=\"1\" "
                "contact_mode=\"physics\">"
                "<Visual mesh=\"models/../../malicious.ydr\"/>"
                "<Wheel x=\"0\" y=\"0\" z=\"1\" radius=\"0.4\" "
                "rest_length=\"0.2\" travel=\"0.2\" spring_rate=\"20000\" "
                "damper_rate=\"2000\" grip_long=\"1\" grip_lat=\"1\" "
                "steer=\"1\" drive=\"1\" brake=\"1\" inertia=\"4\"/>"
                "<Wheel x=\"0\" y=\"0\" z=\"-1\" radius=\"0.4\" "
                "rest_length=\"0.2\" travel=\"0.2\" spring_rate=\"20000\" "
                "damper_rate=\"2000\" grip_long=\"1\" grip_lat=\"1\" "
                "steer=\"0\" drive=\"1\" brake=\"1\" inertia=\"4\"/>"
                "</NorthStarVehicleRig>");
        }catch(std::exception const&){rejected=true;}
        check(rejected,"Traversal in Vehicle Visual mesh reference was accepted");
        std::cout<<"PASS: Scout nvehicle, 4 Jolt wheels, 4 seats, "
                 <<"shared body/wheels and catalog preview contract\n";
        return 0;
    }catch(std::exception const& e){
        std::cerr<<"FAIL starter vehicle asset: "<<e.what()<<"\n";
        return 1;
    }
}
