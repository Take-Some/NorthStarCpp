// Optional gameplay damage policy. This is Engine API state owned by the
// runtime, not a second physics transform authority. No Jolt calls here.
{
    auto encode=[](vehicle_damage::State const& state) {
        return std::string("{\"body\":")+std::to_string(state.body)+
            ",\"engine\":"+std::to_string(state.engine)+
            ",\"steering\":"+std::to_string(state.steering)+
            ",\"runningGear\":"+std::to_string(state.running_gear)+
            ",\"lastDeltaV\":"+std::to_string(state.last_delta_v_mps)+
            ",\"impacts\":"+std::to_string(state.impact_count)+
            ",\"immobilized\":"+(state.immobilized?"true":"false")+"}";
    };
    runtime.bind("engine.vehicle.damage","state",
        [this,encode](std::string_view json) {
            auto a=script_args(json);
            if(a.size()!=1)
                throw std::invalid_argument("vehicle.damageState(index)");
            auto const id=static_cast<std::uint32_t>(script_index(a[0]));
            return encode(script_vehicle_damage.at(id));
        });
    runtime.bind("engine.vehicle.damage","applyImpact",
        [this,encode](std::string_view json) {
            auto a=script_args(json);
            if(a.size()!=2)
                throw std::invalid_argument("vehicle.applyImpact(index,energyJ)");
            auto const id=static_cast<std::uint32_t>(script_index(a[0]));
            float const energy=static_cast<float>(script_number(a[1]));
            auto& state=script_vehicle_damage.at(id);
            auto const& rig=script_vehicle_rigs.at(id);
            vehicle_damage::apply_impact(state,energy,rig.setup.mass);
            return encode(state);
        });
    runtime.bind("engine.vehicle.damage","repair",
        [this](std::string_view json) {
            auto a=script_args(json);
            if(a.size()!=1)
                throw std::invalid_argument("vehicle.repair(index)");
            auto const id=static_cast<std::uint32_t>(script_index(a[0]));
            vehicle_damage::repair(script_vehicle_damage.at(id));
            return std::string("true");
        });
}
