// Independent signal timing and operator control for engine.vehicle.
// Route planner observes signal colors, never manipulates physics poses.
runtime.bind("engine.vehicle.navigation","configureSignal",
    [this](std::string_view json) {
        auto a=script_args(json);
        if(a.size()!=5)
            throw std::invalid_argument(
                "vehicle.configureSignal(id,green,yellow,red,offset)");
        auto const id=static_cast<std::uint32_t>(script_index(a[0]));
        vehicle_traffic::SignalTiming timing{
            static_cast<float>(script_number(a[1])),
            static_cast<float>(script_number(a[2])),
            static_cast<float>(script_number(a[3])),
            static_cast<float>(script_number(a[4]))};
        script_vehicle_junctions.configure(id,timing);
        return std::string("true");
    });
runtime.bind("engine.vehicle.navigation","setSignal",
    [this](std::string_view json) {
        auto a=script_args(json);
        if(a.size()!=2)
            throw std::invalid_argument("vehicle.setSignal(id,color)");
        auto const id=static_cast<std::uint32_t>(script_index(a[0]));
        std::optional<vehicle_traffic::SignalColor> manual;
        if(a[1]=="red")manual=vehicle_traffic::SignalColor::red;
        else if(a[1]=="yellow")manual=vehicle_traffic::SignalColor::yellow;
        else if(a[1]=="green")manual=vehicle_traffic::SignalColor::green;
        else if(a[1]!="auto")
            throw std::invalid_argument("Signal must be red/yellow/green/auto");
        if(preview)
            vehicle_traffic::visual::ensure_signals(
                preview->scene(),script_vehicle_junctions);
        script_vehicle_junctions.set_manual(id,manual);
        return std::string("true");
    });
runtime.bind("engine.vehicle.navigation","signalState",
    [this](std::string_view json) {
        auto a=script_args(json);
        if(a.size()!=1)
            throw std::invalid_argument("vehicle.signalState(id)");
        auto const id=static_cast<std::uint32_t>(script_index(a[0]));
        switch(script_vehicle_junctions.state(id)) {
            case vehicle_traffic::SignalColor::red:
                return script_json_quote("red");
            case vehicle_traffic::SignalColor::yellow:
                return script_json_quote("yellow");
            case vehicle_traffic::SignalColor::green:
                return script_json_quote("green");
        }
        return script_json_quote("red");
    });

// Shared prefab utility: query the configured signal id of a root or any
// descendant after the editor remaps stable IDs during instantiation.
// A template "auto" root resolves to its unique instance entity ID.
runtime.bind("engine.vehicle.navigation","signalIdForEntity",
    [this](std::string_view json) {
        auto a=script_args(json);
        if(a.size()!=1||!preview)
            throw std::invalid_argument("vehicle.signalIdForEntity(index)");
        auto const index=script_index(a[0]);
        auto const& scene=preview->scene();
        if(index>=scene.objects.size())
            throw std::out_of_range("Signal prefab entity index not found");
        auto id=vehicle_traffic::visual::signal_id_for_entity(
            scene,scene.objects[index].node.id);
        if(!id)throw std::invalid_argument(
            "Entity is not part of a configured traffic-signal prefab");
        vehicle_traffic::visual::ensure_signals(scene,script_vehicle_junctions);
        return std::to_string(*id);
    });
