// NorthStar Engine native modular appearance API: included inside App::configure_script_bindings.
// Only source YDD paths are supplied by scripts. Composition, mesh material
// caching, shared rig compatibility and animation state are all native C++.
{
    auto appearance_actor=[this,script_owner,
        generation=script_scene_generation](std::size_t index)->SceneObject const& {
        if(!preview || generation!=script_scene_generation)
            throw std::out_of_range("Stale appearance scene context");
        auto const& objects=preview->scene().objects;
        if(index>=objects.size() ||
           (index>=preview->authored_object_count() &&
            !preview->runtime_alive(index)))
            throw std::out_of_range("Appearance actor no longer exists");
        auto const& actor=objects[index];
        if(index>=preview->authored_object_count()) {
            auto const it=script_spawn_owners.find(actor.node.id);
            if(it==script_spawn_owners.end() || it->second!=script_owner)
                throw std::invalid_argument("Appearance needs script-owned runtime actor");
        }
        if(!actor.node.id || actor.node.asset.size()<4 ||
           actor.node.asset.substr(actor.node.asset.size()-4)!=".ydd")
            throw std::invalid_argument("Appearance requires skinned YDD actor");
        return actor;
    };
    runtime.bind("engine.character.appearance","equip",
        [this,appearance_actor](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=3 && args.size()!=4)
                throw std::invalid_argument("appearance.equip(index,slot,model[,section])");
            auto const index=runtime_script_contracts::script_index(args[0]);
            auto const& actor=appearance_actor(index);
            if(!script_assets || script_assets->size(actor.node.asset)==0 ||
               script_assets->size(args[2])==0)
                throw std::out_of_range("Appearance source model not in current VFS");
            auto const slot=parse_appearance_slot(args[1]);
            if(!slot)throw std::invalid_argument("Unknown modular appearance slot");
            auto key=character_appearance_state->equip(
                actor.node.id,actor.node.asset,*slot,
                {args[2],args.size()==4?args[3]:std::string{}});
            return script_json_quote(key);
        });
    runtime.bind("engine.character.appearance","unequip",
        [this,appearance_actor](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=2)
                throw std::invalid_argument("appearance.unequip(index,slot)");
            auto const& actor=appearance_actor(
                runtime_script_contracts::script_index(args[0]));
            auto const slot=parse_appearance_slot(args[1]);
            if(!slot)throw std::invalid_argument("Unknown modular appearance slot");
            return script_json_quote(
                character_appearance_state->unequip(actor.node.id,*slot));
        });
    runtime.bind("engine.character.appearance","slot",
        [this,appearance_actor](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=2)
                throw std::invalid_argument("appearance.slot(index,slot)");
            auto const& actor=appearance_actor(
                runtime_script_contracts::script_index(args[0]));
            auto const slot=parse_appearance_slot(args[1]);
            if(!slot)throw std::invalid_argument("Unknown modular appearance slot");
            auto current=character_appearance_state->inspect(actor.node.id);
            if(!current)return script_json_quote("");
            auto const& part=current->parts[static_cast<std::size_t>(*slot)];
            return script_json_quote(part.section.empty()?part.model:
                                     part.model+"@"+part.section);
        });
    runtime.bind("engine.character.appearance","serialize",
        [this,appearance_actor](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)
                throw std::invalid_argument("appearance.serialize(index)");
            auto const& actor=appearance_actor(
                runtime_script_contracts::script_index(args[0]));
            return script_json_quote(
                character_appearance_state->serialize(actor.node.id));
        });
    runtime.bind("engine.character.appearance","restore",
        [this,appearance_actor](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=2)
                throw std::invalid_argument("appearance.restore(index,payload)");
            auto const& actor=appearance_actor(
                runtime_script_contracts::script_index(args[0]));
            if(!script_assets)
                throw std::runtime_error("Appearance restore requires VFS");
            if(!args[1].empty()) {
                auto snapshot=parse_appearance_snapshot(args[1]);
                for(auto const& part:snapshot.parts)
                    if(!part.model.empty() && script_assets->size(part.model)==0)
                        throw std::out_of_range("Missing appearance resource on restore");
            }
            return script_json_quote(
                character_appearance_state->restore(actor.node.id,args[1]));
        });
    runtime.bind("engine.character.appearance","reset",
        [this,appearance_actor](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)
                throw std::invalid_argument("appearance.reset(index)");
            auto const& actor=appearance_actor(
                runtime_script_contracts::script_index(args[0]));
            character_appearance_state->erase(actor.node.id);
            return std::string("true");
        });
}
