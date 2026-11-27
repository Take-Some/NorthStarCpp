// Engine Vehicle Traffic, Damage and Occupant math regression.
#include "../engine/northstarcpp/modules/host/vehicle_traffic_ai.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_road_graph_xml.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_junction_control.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_signal_visual.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_lane_safety.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_ai_lod.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_damage_runtime.hpp"
#include "../engine/northstarcpp/modules/host/vehicle_occupant_pose.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace northstarcpp;
static void require(bool value,char const* why) {
    if(!value)throw std::runtime_error(why);
}
static bool near(float x,float y,float eps=.001f) {
    return std::abs(x-y)<=eps;
}
int main() {
    try {
        auto road=vehicle_traffic::parse_road_graph_xml(
            "<NorthStarRoadGraph version=\"1\">"
            "<Node id=\"1\" x=\"0\" z=\"0\"/>"
            "<Node id=\"2\" x=\"10\" z=\"0\"/>"
            "<Node id=\"3\" x=\"0\" z=\"10\"/>"
            "<Node id=\"4\" x=\"10\" z=\"10\"/>"
            "<Link from=\"1\" to=\"2\" speed_mps=\"10\"/>"
            "<Link from=\"2\" to=\"4\" speed_mps=\"10\" signal=\"17\" lane=\"2\" lane_width=\"4.2\"/>"
            "<Link from=\"1\" to=\"3\" speed_mps=\"2\"/>"
            "<Link from=\"3\" to=\"4\" speed_mps=\"10\"/>"
            "</NorthStarRoadGraph>");
        auto path=road.route(1,4);
        require(path.reachable && path.nodes.size()==3 &&
                path.nodes[1]==2 && near(path.estimated_seconds,2.f),
                "Directed lane route must prefer minimum travel time");
        require(!road.route(4,1).reachable,
                "One-way road graph incorrectly accepted reverse shortcut");
        require(road.nearest(9.f,9.f)==4,
                "Nearest lane node lookup failed");

        require(road.edge(2,4).signal_id==17&&
                road.edge(2,4).lane_id==2 &&
                near(road.edge(2,4).lane_width_m,4.2f),
                "Road XML did not retain controlled lane metadata");
        vehicle_traffic::JunctionController lights;
        lights.configure(17,{2.f,1.f,2.f,0.f});
        require(lights.state(17)==vehicle_traffic::SignalColor::green,
                "Signal must start green");
        for(int n=0;n<9;++n)lights.tick(.25f);
        require(lights.state(17)==vehicle_traffic::SignalColor::yellow,
                "Green/yellow signal transition failed");
        require(!lights.may_enter(17,1.f,10.f,3.f),
                "Yellow did not require a safe stop");
        require(lights.may_enter(17,12.f,2.f,3.f),
                "Yellow dilemma zone not implemented");
        for(int n=0;n<4;++n)lights.tick(.25f);
        require(lights.state(17)==vehicle_traffic::SignalColor::red,
                "Yellow/red transition failed");
        require(!lights.may_enter(17,15.f,1.f,3.f),
                "Red signal allowed entry");
        lights.set_manual(17,vehicle_traffic::SignalColor::green);
        require(lights.may_enter(17,0.f,0.f,3.f),
                "Manual green did not unblock");
        lights.set_manual(17,std::nullopt);
        // Visual source is authoritative JunctionController, not a script
        // timer: exactly one source-derived GTA lens is visible per signal.
        Scene authored;
        for(std::uint64_t n=0;n<6;++n) {
            SceneObject obj{};
            obj.node.id=n+100;
            obj.node.visible=false;
            authored.objects.push_back(obj);
            auto const signal=n<3u?17u:18u;
            auto const color=n%3u==0u?"red":n%3u==1u?"yellow":"green";
            authored.components.push_back({n+100,
                vehicle_traffic::visual::component_type,1,
                std::to_string(signal)+" "+color});
        }
        lights.configure(17,{2.f,1.f,2.f,-1.f}); // 3.25s => yellow
        lights.configure(18,{2.f,1.f,2.f,3.5f}); // starts red
        auto rendered=authored;
        auto stats=vehicle_traffic::visual::apply(rendered,lights);
        require(stats.bindings==6 && stats.lit==2 &&
                !rendered.objects[0].node.visible &&
                rendered.objects[1].node.visible &&
                rendered.objects[3].node.visible &&
                !rendered.objects[4].node.visible,
                "Source-derived lens colors do not follow automatic junctions");
        require(!authored.objects[1].node.visible,
                "Traffic lamp renderer modified authoritative Scene");
        lights.set_manual(17,vehicle_traffic::SignalColor::green);
        lights.set_manual(18,vehicle_traffic::SignalColor::yellow);
        rendered=authored;
        stats=vehicle_traffic::visual::apply(rendered,lights);
        require(stats.lit==2 &&
                rendered.objects[2].node.visible &&
                rendered.objects[4].node.visible,
                "Manual traffic colors did not update the same original lens");
        lights.set_manual(17,std::nullopt);
        lights.set_manual(18,std::nullopt);
        rendered=authored;
        stats=vehicle_traffic::visual::apply(rendered,lights);
        require(stats.lit==2 && rendered.objects[1].node.visible &&
                rendered.objects[3].node.visible,
                "Automatic mode did not restore traffic lamp phases");
        require(lights.state(999)==vehicle_traffic::SignalColor::red,
                "Unknown signal must fail closed");
        // Two instances of the same reusable shared prefab receive distinct
        // signal ids through scene object remapping, without script timers.
        Scene templates;
        for(std::uint64_t n=0;n<2;++n) {
            auto root=std::uint64_t(900+n*10);
            SceneObject parent{};
            parent.node.id=root;
            parent.node.visible=false;
            templates.objects.push_back(parent);
            templates.components.push_back({root,
                vehicle_traffic::visual::controller_component_type,1,
                n==0?"auto 2 1 2 0":"auto 2 1 2 3.5"});
            for(std::uint64_t k=0;k<3;++k) {
                SceneObject lamp{};
                lamp.node.id=root+k+1;
                lamp.node.parent=root;
                lamp.node.visible=false;
                templates.objects.push_back(lamp);
                templates.components.push_back({root+k+1,
                    vehicle_traffic::visual::component_type,1,
                    k==0?"red":k==1?"yellow":"green"});
            }
        }
        require(vehicle_traffic::visual::ensure_signals(templates,lights)==2 &&
                lights.contains(900)&&lights.contains(910),
                "Instanced traffic prefab did not self-register controllers");
        require(vehicle_traffic::visual::signal_id_for_entity(
                    templates,902)==900 &&
                vehicle_traffic::visual::signal_id_for_entity(
                    templates,913)==910,
                "Prefab signals do not inherit remapped stable root IDs");
        auto visual_copy=templates;
        auto auto_stats=vehicle_traffic::visual::apply(visual_copy,lights);
        require(auto_stats.bindings==6&&auto_stats.lit==2 &&
                visual_copy.objects[3].node.visible &&
                visual_copy.objects[5].node.visible &&
                !templates.objects[3].node.visible,
                "Two independent signal prefabs have incorrect automatic phases");
        lights.set_manual(900,vehicle_traffic::SignalColor::red);
        lights.set_manual(910,vehicle_traffic::SignalColor::yellow);
        visual_copy=templates;
        auto_stats=vehicle_traffic::visual::apply(visual_copy,lights);
        require(auto_stats.lit==2&&visual_copy.objects[1].node.visible &&
                visual_copy.objects[6].node.visible,
                "Manual overrides failed on independently remapped prefabs");
        vehicle_traffic::LaneObservation lane{60.f,50.f,12.f,18.f,true,true};
        VehicleTrafficProfile driver;
        require(vehicle_traffic::safe_lane_change(lane,driver),
                "Safe lane change was blocked");
        lane.rear_gap_m=5.f;
        require(!vehicle_traffic::safe_lane_change(lane,driver),
                "Fast rear traffic not respected");
        lane.rear_gap_m=50.f;lane.lateral_clear=false;
        require(!vehicle_traffic::safe_lane_change(lane,driver),
                "Side obstacle ignored");
        vehicle_traffic::VehicleAiScheduler scheduler;
        require(scheduler.due(7,.01f,10.f),
                "Near AI must be updated every frame");
        require(scheduler.due(7,.01f,10.f),
                "Near AI decisions cannot skip frames");
        require(scheduler.due(8,.01f,220.f),
                "Mid-distance AI must receive an initial tick");
        require(!scheduler.due(8,.01f,220.f),
                "Mid-distance AI LOD did not throttle");
        bool medium_resumed=false;
        for(int n=0;n<15;++n)medium_resumed|=
            scheduler.due(8,.01f,220.f);
        require(medium_resumed,"Mid-range AI starved");
        require(scheduler.due(9,.01f,1500.f),
                "Far AI must receive an initial tick");
        require(!scheduler.due(9,.01f,1500.f),
                "Dormant LOD did not throttle");
        require(scheduler.metrics().skipped>=2u,
                "AI LOD instrumentation failed");
        vehicle_traffic::Observation o;
        o.target_z=200.f;o.route_speed=22.f;o.speed=10.f;
        VehicleTrafficProfile p;
        p.cruise_speed_mps=15.f;
        p.minimum_gap_m=3.f;p.headway_seconds=1.5f;
        p.comfortable_brake_mps2=3.f;
        auto approach=o;
        approach.speed=0.f;
        approach.obstacle_distance=p.minimum_gap_m+6.f;
        auto limited=vehicle_traffic::plan(approach,p);
        float const v=limited.target_speed;
        require(v>0.f && v*p.headway_seconds+v*v/(2.f*p.comfortable_brake_mps2)<=6.001f,
                "Approach speed exceeded the headway and braking envelope");
        approach.target_x=approach.x;
        approach.target_z=approach.z;
        approach.speed=-3.f;
        require(!vehicle_traffic::plan(approach,p).arrived,
                "A reversing vehicle was marked parked at its waypoint");
        auto cruising=vehicle_traffic::plan(o,p);
        require(cruising.target_speed<=15.f && cruising.throttle>0.f,
                "Cruise profile not applied");
        o.obstacle_distance=15.f; // less than 3 + 10*1.5 m
        auto stopped=vehicle_traffic::plan(o,p);
        require(stopped.obstacle_hold && stopped.throttle==0.f &&
                stopped.brake>.3f,"Vehicle did not brake for obstacle");
        o.obstacle_distance=100.f;
        auto clear=vehicle_traffic::plan(o,p);
        require(!clear.obstacle_hold && clear.target_speed>0.f,
                "Vehicle did not resume on clear road");
        o.speed=0.f;o.target_z=1.f;o.radius=2.f;
        require(vehicle_traffic::plan(o,p).arrived,"Waypoint did not complete");
        o.speed=std::numeric_limits<float>::quiet_NaN();
        auto invalid=vehicle_traffic::plan(o,p);
        require(invalid.brake==1.f && invalid.throttle==0.f,
                "Invalid traffic input not fail-closed");

        vehicle_damage::State d;
        vehicle_damage::apply_impact(d,250.f,1000.f);
        require(near(d.body,1.f)&&d.impact_count==1,
                "Parking contact incorrectly damaged vehicle");
        vehicle_damage::apply_impact(d,500000.f,1000.f);
        require(d.body<1.f&&d.engine<1.f&&
                vehicle_damage::throttle_scale(d)<1.f,
                "Significant impact did not degrade vehicle handling");
        vehicle_damage::repair(d);
        require(near(d.body,1.f)&&d.impact_count==0,
                "Vehicle repair failed");
        bool invalid_energy=false;
        try {vehicle_damage::apply_impact(d,-1.f,1000.f);}
        catch(std::invalid_argument const&){invalid_energy=true;}
        require(invalid_energy,"Negative impact energy accepted");

        NorthStarPhysicsVehiclePose body{};
        body.size=sizeof(body);
        body.x=10.f;body.y=2.f;body.z=20.f;
        // Quarter turn about Y: local forward +Z is world +X.
        body.rotation[0]=0.f;body.rotation[1]=0.f;body.rotation[2]=-1.f;
        body.rotation[3]=0.f;body.rotation[4]=1.f;body.rotation[5]=0.f;
        body.rotation[6]=1.f;body.rotation[7]=0.f;body.rotation[8]=0.f;
        body.linear_velocity[0]=3.f;body.linear_velocity[2]=4.f;
        body.angular_velocity[1]=1.f;
        NorthStarVehicleSeatConfig seat{};
        seat.size=sizeof(seat);
        seat.position[0]=1.f;seat.position[1]=3.f;seat.position[2]=2.f;
        auto const frame=vehicle_access::resolve(body,seat,2.f);
        require(near(frame.position[0],12.f)&&near(frame.position[1],5.f)&&
                near(frame.position[2],19.f),
                "Passenger socket not attached to 6DOF chassis transform");
        require(near(frame.velocity[0],2.f)&&near(frame.velocity[2],2.f),
                "Passenger exit velocity did not inherit angular motion");
        require(near(frame.yaw_rad,1.57079632679f),
                "Passenger facing not inherited from chassis");

        std::cout<<"Vehicle traffic/damage/occupant core PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
