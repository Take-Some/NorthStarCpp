// Project-local .nvehicle XML format validation and 8-wheel MT28 regression.
#include "../engine/northstarcpp/modules/host/vehicle_rig_xml.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_rig_authoring.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
int main(int argc,char** argv) {
    try {
        if(argc==3 && std::string(argv[1])=="--v4") {
            std::ifstream in(argv[2],std::ios::binary);
            if(!in)throw std::runtime_error("Missing .nvehicle v4 example");
            auto rig=northstarcpp::parse_vehicle_rig_xml(
                std::string(std::istreambuf_iterator<char>(in),
                            std::istreambuf_iterator<char>()));
            if(!rig.identity || !rig.handling || !rig.traffic ||
               rig.identity->vehicle_class!="bus" ||
               rig.wheels.size()!=8 || rig.seats.size()!=21 ||
               rig.contact_mode!="physics")
                throw std::runtime_error("MT28 v4 example contract mismatch");
            std::cout<<"MT28 .nvehicle v4 example PASS\n";
            return 0;
        }
        if(argc==4 && std::string(argv[1])=="--rustsea") {
            auto read=[](char const* filename) {
                std::ifstream stream(filename,std::ios::binary);
                if(!stream)throw std::runtime_error("Missing Rust Sea vehicle rig");
                std::string xml((std::istreambuf_iterator<char>(stream)),
                                std::istreambuf_iterator<char>());
                return northstarcpp::parse_vehicle_rig_xml(xml);
            };
            auto bastion=read(argv[2]);
            auto enemy=read(argv[3]);
            if(bastion.contact_mode!="flat" || enemy.contact_mode!="flat" ||
               bastion.wheels.size()!=14 || enemy.wheels.size()!=8 ||
               bastion.setup.mass!=95000.f || enemy.setup.mass!=26000.f ||
               bastion.seats.size()!=1 || enemy.seats.size()!=1 ||
               bastion.seats[0].role!=1 || enemy.seats[0].role!=1 ||
               bastion.wheels[0].radius!=1.88f ||
               bastion.wheels.back().mount[0]!=23.f)
                throw std::runtime_error("Rust Sea city vehicle rig mismatch");
            for(auto const& wheel:bastion.wheels)
                if(wheel.drive_factor!=1.f || wheel.brake_factor!=1.f ||
                   wheel.steer_factor!=0.f)
                    throw std::runtime_error("Bastion tracked drive configuration invalid");
            std::cout<<"Sea of Rust vehicle rigs: Bastion 14 wheels/95t "
                     <<"and Rust Wren 8 wheels/26t PASS" << std::endl;
            return 0;
        }
        if(argc<2 || argc>3)throw std::runtime_error("Expected MT28 rig and optional powertrain sample");
        std::ifstream source(argv[1],std::ios::binary);
        if(!source)throw std::runtime_error("Cannot open MT28 rig XML");
        std::string data((std::istreambuf_iterator<char>(source)),
                          std::istreambuf_iterator<char>());
        auto rig=northstarcpp::parse_vehicle_rig_xml(data);
        auto descriptor=rig.view();
        if(descriptor.wheel_count!=8 || descriptor.seat_count!=21 ||
           descriptor.mass<10000.f || descriptor.mass>20000.f ||
           rig.contact_mode!="physics" || rig.wheels[0].radius<=0.f ||
           rig.seats[0].role!=1 || rig.wheel_visual_nodes.size()!=8 ||
           rig.doors.size()!=2 || rig.door_visual_nodes.size()!=2 ||
           rig.door_visual_nodes[0]!="MT28 Door Debug Left" ||
           rig.door_visual_nodes[1]!="MT28 Door Debug Right" ||
           rig.doors[0].open_angle<=0.f ||
           rig.doors[1].open_angle>=0.f)
            throw std::runtime_error("MT28 wheel/seat/weight contract mismatch");
        // Native typed .nvehicle authoring must retain every other wheel,
        // all seats, doors and the source's underlying format.
        auto wheelEdit=northstarcpp::vehicle_authoring::ScalarEdit{
            northstarcpp::vehicle_authoring::Section::wheel,0,"spring_rate",
            rig.wheels[0].spring_rate*1.05f};
        auto editedXml=northstarcpp::vehicle_authoring::patch_xml(data,wheelEdit);
        auto editedRig=northstarcpp::parse_vehicle_rig_xml(editedXml);
        if(editedRig.wheels.size()!=rig.wheels.size() ||
           editedRig.seats.size()!=rig.seats.size() ||
           editedRig.wheels.front().spring_rate==rig.wheels.front().spring_rate ||
           editedRig.wheels.back().spring_rate!=rig.wheels.back().spring_rate)
            throw std::runtime_error("Typed wheel edit changed unrelated vehicle parts");
        bool unsafeEdit=false;
        try {
            (void)northstarcpp::vehicle_authoring::patch_xml(data,
                {northstarcpp::vehicle_authoring::Section::wheel,0,
                 "engine_force",1.f});
        }catch(std::invalid_argument const&) {unsafeEdit=true;}
        if(!unsafeEdit)
            throw std::runtime_error("Unrecognized wheel field was writable");
        unsafeEdit=false;
        try {
            (void)northstarcpp::vehicle_authoring::patch_xml(data,
                {northstarcpp::vehicle_authoring::Section::wheel,0,
                 "radius",-1.f});
        }catch(std::exception const&) {unsafeEdit=true;}
        if(!unsafeEdit)
            throw std::runtime_error("Physically invalid wheel radius accepted");
        // v3 adds an independent, strictly validated powertrain section.
        auto upgraded=data;
        auto const marker=std::string("version=\"2\"");
        auto const location=upgraded.find(marker);
        if(location==std::string::npos)
            throw std::runtime_error("Expected legacy v2 fixture");
        upgraded.replace(location,marker.size(),"version=\"3\"");
        auto const powertrain=std::string(
            "<Powertrain automatic=\"1\" reverse_ratio=\"3.1\" "
            "final_drive=\"3.8\" efficiency=\"0.88\" "
            "peak_torque=\"300\" idle_rpm=\"850\" "
            "redline_rpm=\"6000\" shift_up_rpm=\"4400\" "
            "shift_down_rpm=\"1450\" shift_seconds=\"0.11\">"
            "<Gear ratio=\"3.3\"/><Gear ratio=\"2.2\"/>"
            "<Gear ratio=\"1.4\"/><Gear ratio=\"0.92\"/>"
            "</Powertrain>");
        auto const end=upgraded.find("</NorthStarVehicleRig>");
        if(end==std::string::npos)throw std::runtime_error("Broken XML fixture");
        upgraded.insert(end,powertrain);
        auto version3=northstarcpp::parse_vehicle_rig_xml(upgraded);
        if(!version3.powertrain || version3.powertrain->forward_gear_count!=4 ||
           version3.powertrain->ratios[3]!=.92f)
            throw std::runtime_error("Vehicle v3 Powertrain XML rejected");
        // v4 adds provider-neutral handling plus descriptive identity/traffic.
        auto version4=upgraded;
        auto const v3marker=std::string("version=\"3\"");
        auto const v3pos=version4.find(v3marker);
        if(v3pos==std::string::npos)throw std::runtime_error("v3 marker missing");
        version4.replace(v3pos,v3marker.size(),"version=\"4\"");
        auto const v4end=version4.find("</NorthStarVehicleRig>");
        version4.insert(v4end,
            "<Identity model=\"mt28\" manufacturer=\"Mahir\" class=\"bus\"/>"
            "<Handling front_drive_bias=\"0.25\" front_brake_bias=\"0.65\" "
            "steering_factor=\"0.8\" longitudinal_grip=\"1.1\" "
            "lateral_grip=\"1.2\" spring_factor=\"1.1\" "
            "damper_factor=\"1.2\" air_drag_factor=\"1.1\" "
            "rolling_factor=\"1.1\"/>"
            "<Traffic cruise_speed_mps=\"12\" minimum_gap_m=\"3\" "
            "headway_seconds=\"1.5\" comfortable_brake_mps2=\"3\" "
            "obey_signals=\"1\" allow_overtake=\"0\"/>");
        auto v4=northstarcpp::parse_vehicle_rig_xml(version4);
        if(!v4.handling || !v4.identity || !v4.traffic ||
           v4.identity->vehicle_class!="bus" ||
           v4.wheels.size()!=8 || v4.traffic->allow_overtake)
            throw std::runtime_error("Vehicle v4 handling metadata invalid");
        float front_drive=0.f,total_drive=0.f;
        float min_z=1e9f,max_z=-1e9f;
        for(auto const& w:v4.wheels) {
            min_z=std::min(min_z,w.mount[2]);
            max_z=std::max(max_z,w.mount[2]);
        }
        for(auto const& w:v4.wheels) {
            total_drive+=w.drive_factor;
            if(w.mount[2]>(min_z+max_z)*.5f)front_drive+=w.drive_factor;
        }
        if(total_drive<.99f || std::abs(front_drive/total_drive-.25f)>.001f ||
           std::abs(v4.setup.aerodynamic_drag-
                    version3.setup.aerodynamic_drag*1.1f)>.01f)
            throw std::runtime_error("Vehicle v4 handling did not affect rig");
        bool rejectedV4=false;
        auto invalidV4=version4;
        auto const badBias=std::string("front_drive_bias=\"0.25\"");
        auto const atBias=invalidV4.find(badBias);
        if(atBias==std::string::npos)throw std::runtime_error("Bias fixture missing");
        invalidV4.replace(atBias,badBias.size(),"front_drive_bias=\"-0.25\"");
        try {northstarcpp::parse_vehicle_rig_xml(invalidV4);}
        catch(std::exception const&) {rejectedV4=true;}
        if(!rejectedV4)throw std::runtime_error("Invalid handling accepted");
        bool invalidPowertrain=false;
        auto invalid=upgraded;
        auto const ratio=invalid.find("ratio=\"2.2\"");
        if(ratio==std::string::npos)
            throw std::runtime_error("Expected second gear fixture");
        invalid.replace(ratio,std::string("ratio=\"2.2\"").size(),
                       "ratio=\"4.0\"");
        try {northstarcpp::parse_vehicle_rig_xml(invalid);}
        catch(std::exception const&) {invalidPowertrain=true;}
        if(!invalidPowertrain)
            throw std::runtime_error("Invalid gear order accepted");
        if(argc>=3) {
            std::ifstream example(argv[2],std::ios::binary);
            if(!example)throw std::runtime_error("Powertrain v3 example missing");
            std::string sample((std::istreambuf_iterator<char>(example)),
                               std::istreambuf_iterator<char>());
            auto parsed=northstarcpp::parse_vehicle_rig_xml(sample);
            if(!parsed.powertrain || parsed.contact_mode!="flat" ||
               parsed.wheels.size()!=8 || parsed.powertrain->forward_gear_count!=4)
                throw std::runtime_error("Powertrain v3 sample invalid");
        }
        bool bad=false;
        try {northstarcpp::parse_vehicle_rig_xml(
            "<NorthStarVehicleRig version=\"1\"/>");}
        catch(std::exception const&) {bad=true;}
        if(!bad)throw std::runtime_error("Unsupported XML version accepted");
        std::cout<<"MT28 .nvehicle: 8 wheels / 21 seats / XML schema PASS\n";
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
