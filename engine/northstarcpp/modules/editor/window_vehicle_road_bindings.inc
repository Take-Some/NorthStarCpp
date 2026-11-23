// Project-local road graph authoring and lane route dispatch. A RoadGraph is
// topology only; all steering and chassis pose remain engine.vehicle/Jolt owned.
runtime.bind("engine.vehicle.navigation","loadRoadGraph",
    [this](std::string_view json) {
        auto a=script_args(json);
        if(a.size()!=1||!script_assets)
            throw std::invalid_argument("vehicle.loadRoadGraph(path)");
        auto const& path=a[0];
        if(path.size()<18||path.size()>160||
           path.compare(0,9,"vehicles/")!=0 ||
           path.substr(path.size()-7)!=".nroads" ||
           path.find("..")!=std::string::npos ||
           path.find(':')!=std::string::npos ||
           path.find('\\')!=std::string::npos ||
           path.find("//")!=std::string::npos)
            throw std::invalid_argument("Road network must be vehicles/*.nroads");
        if(script_assets->size(path)>1048576u)
            throw std::length_error("Road graph XML exceeds 1 MiB");
        auto bytes=script_assets->read(path);
        auto parsed=vehicle_traffic::parse_road_graph_xml(std::string_view(
            reinterpret_cast<char const*>(bytes.data()),bytes.size()));
        if(parsed.node_count()==0 || parsed.link_count()==0)
            throw std::invalid_argument("Road graph has no navigable links");
        vehicle_traffic::JunctionController updated;
        for(auto const& signal:parsed.signals())
            updated.configure(signal.id,{signal.green_s,signal.yellow_s,
                                          signal.red_s,signal.offset_s});
        script_road_graph=std::move(parsed);
        script_vehicle_junctions=std::move(updated);
        script_vehicle_road_routes.clear();
        return std::string("{\"nodes\":")+
            std::to_string(script_road_graph->node_count())+
            ",\"links\":"+std::to_string(script_road_graph->link_count())+"}";
    });
#include "window_vehicle_junction_bindings.inc"
runtime.bind("engine.vehicle.navigation","routeTo",
    [this](std::string_view json) {
        auto a=script_args(json);
        if(a.size()!=5||!script_vehicle||!script_road_graph)
            throw std::invalid_argument(
                "vehicle.routeTo(index,x,z,speed,radius) needs a loaded road graph");
        auto const id=static_cast<std::uint32_t>(script_index(a[0]));
        auto const goal_x=static_cast<float>(script_number(a[1]));
        auto const goal_z=static_cast<float>(script_number(a[2]));
        auto const speed=static_cast<float>(script_number(a[3]));
        auto const radius=static_cast<float>(script_number(a[4]));
        if(!std::isfinite(goal_x)||!std::isfinite(goal_z)||
           !std::isfinite(speed)||!std::isfinite(radius)||
           speed<=0.f||speed>90.f||radius<.5f||radius>100.f)
            throw std::invalid_argument("Invalid vehicle route destination/limits");
        auto const state=script_vehicle->state(id);
        float px=state.position[0],pz=state.position[2];
        if(script_vehicle_native.count(id)) {
            auto const pose=preview->native_vehicle_pose(id);
            px=pose.x;pz=pose.z;
        }
        auto const& graph=*script_road_graph;
        auto const first=graph.nearest(px,pz);
        auto const last=graph.nearest(goal_x,goal_z);
        auto const result=graph.route(first,last);
        if(!result.reachable || result.nodes.size()>2048u)
            throw std::runtime_error("No bounded directed road route available");
        VehicleRoadRoute plan;
        plan.stops.reserve(result.nodes.size()*2+1u);
        plan.signal_on_departure.reserve(result.nodes.size()*2+1u);
        plan.lane_change_on_departure.reserve(result.nodes.size()*2+1u);
        plan.lane_width_on_departure.reserve(result.nodes.size()*2+1u);
        auto push_stop=[&](VehicleTarget stop,std::uint32_t signal,
                           std::uint8_t change,float width) {
            plan.stops.push_back(stop);
            plan.signal_on_departure.push_back(signal);
            plan.lane_change_on_departure.push_back(change);
            plan.lane_width_on_departure.push_back(width);
        };
        for(std::size_t k=1;k<result.nodes.size();++k) {
            auto const from=result.nodes[k-1],to=result.nodes[k];
            auto const& segment=graph.edge(from,to);
            auto const& start=graph.node(from);
            auto const& end=graph.node(to);
            // Every controlled junction and lane change is entered from
            // an explicit upstream stop line / maneuver gate.
            if(segment.signal_id||segment.lane_change) {
                if(plan.stops.empty() ||
                   std::hypot(plan.stops.back().x-start.x,
                              plan.stops.back().z-start.z)>.10f) {
                    push_stop({start.x,start.z,
                               std::min(speed,segment.speed_limit_mps),
                               std::max(1.5f,radius)},
                              segment.signal_id,segment.lane_change,
                              segment.lane_width_m);
                } else {
                    plan.signal_on_departure.back()=segment.signal_id;
                    plan.lane_change_on_departure.back()=segment.lane_change;
                    plan.lane_width_on_departure.back()=segment.lane_width_m;
                }
            }
            push_stop({end.x,end.z,std::min(speed,segment.speed_limit_mps),
                       std::max(3.f,radius)},0u,0u,segment.lane_width_m);
        }
        push_stop({goal_x,goal_z,speed,radius},0u,0u,3.5f);
        auto const first_stop=plan.stops.front();
        // Provider validates its vehicle-specific maximum design speed.
        script_vehicle->waypoint(id,first_stop.x,first_stop.z,
                                 first_stop.speed,first_stop.radius);
        script_vehicle_targets.insert_or_assign(id,first_stop);
        script_vehicle_road_routes.insert_or_assign(id,std::move(plan));
        return std::string("{\"nodes\":")+
            std::to_string(result.nodes.size())+
            ",\"estimateSeconds\":"+std::to_string(result.estimated_seconds)+"}";
    });
