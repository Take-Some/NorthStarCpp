// Collision residency and vehicle protection, included by physics.cpp inside namespace northstarcpp.
std::size_t PhysicsScene::sync_scene_residency(
    SceneWorld const& scene_world, Vector3 protected_position)
{
    // The ECS provider is independent of the physics collision residency
    // extension. An older physics DLL retains safe, eager collision fallback.
    if (!std::isfinite(protected_position.x) ||
        !std::isfinite(protected_position.y) ||
        !std::isfinite(protected_position.z))
        throw std::invalid_argument("Invalid protected position for collision streaming");
    auto const& objects=state->snapshot.objects;
    auto const& authored=scene_world.source().objects;
    const auto controlled=state->controller.controlled_index(state->snapshot);
    const auto* pawn_position=controlled ? &objects[*controlled].position : nullptr;
    if (objects.size()<authored.size() ||
        state->authored_count!=authored.size() ||
        objects.size()!=state->resident_mask.size())
        throw std::runtime_error("Collision streaming source indices do not match physics world");
    // A pawn query searches every SceneComponentBlob. Calling it for each
    // of 20k city objects multiplies the full component walk by object count.
    // Build the exact set once each residency frame instead; component edits
    // and runtime pawn changes remain visible at the next frame boundary.
    const bool legacy_pawn_scan=std::getenv(
        "NORTHSTARCPP_QA_SLOW_PAWN_RESIDENCY")!=nullptr;
    std::unordered_set<std::uint64_t> pawns;
    if(!legacy_pawn_scan) {
        for(auto const& component:state->snapshot.components)
            if(component.entity_id &&
               component.type==player_character::pawn_type &&
               component.version==player_character::version &&
               player_character::detail::pawn_valid(nullptr,component.version,
                   component.payload.data(),component.payload.size()))
                pawns.insert(component.entity_id);
    }
    auto& vehicle_guards=state->vehicle_residency_guards;
    vehicle_guards.clear();
    vehicle_guards.reserve(state->native_vehicles.size());
    for(auto id:state->native_vehicles) {
        NorthStarPhysicsVehiclePose pose{};pose.size=sizeof(pose);
        if(!state->vehicle_api || !state->vehicle_api->pose(state->world,id,&pose))
            throw state->module.error("Vehicle streaming pose unavailable");
        vehicle_guards.push_back(physics_detail::VehicleResidencyGuard::from_pose(pose));
    }
    std::size_t changed=0;
    for (std::size_t i=0;i<authored.size();++i) {
        auto const& object=objects[i];
        auto const& node=authored[i].node;
        if (node.id!=object.node.id)
            throw std::runtime_error("Collision streaming stable ID mismatch");
        // Never detach dynamic traffic/NPCs or their player controller.
        const bool pawn=legacy_pawn_scan?
            scene_pawn::is_pawn(state->snapshot,object):
            pawns.find(object.node.id)!=pawns.end();
        if (pawn || object.mass>0.f ||
            state->native_vehicles.count(static_cast<std::uint32_t>(i)))
            continue;
        // Preserve static world surfaces with no sector assignment (terrain,
        // persistent roads and other collision assets).
        if (node.cell.empty() && node.collision)
            continue;
        auto const protect=std::max(32.f,object.size*2.f);
        auto const within_protection_radius=[&](Vector3 center) {
            const auto delta=object.position-center;
            return delta.x*delta.x+delta.y*delta.y+delta.z*delta.z<=protect*protect;
        };
        // Keep the current Pawn's colliders even with a spectator or cutscene
        // camera far away. The camera still needs its own collision coverage.
        const bool nearby=within_protection_radius(protected_position) || (pawn_position && within_protection_radius(*pawn_position));
        bool vehicle_nearby=false;
        for(auto const& guard:vehicle_guards) {
            if(guard.contains(object.position.x,object.position.y,
                              object.position.z,object.size)) {
                vehicle_nearby=true;
                break;
            }
        }
        bool const desired=node.collision &&
            (nearby || vehicle_nearby || scene_world.object_resident(i));
        if (state->resident_mask[i] == static_cast<uint8_t>(desired))
            continue;
        if (state->residency_api) {
            if (!state->residency_api->set_static_resident(
                    state->world,static_cast<uint32_t>(i),desired ? 1u : 0u))
                throw state->module.error("Cannot change static collision residency");
            state->resident_mask[i]=static_cast<uint8_t>(desired);
            ++changed;
        }
    }
    (void)state->ecs.reconcile_scene_residency(state->authored_snapshot,scene_world);
    return changed;
}
