// Native vehicle controls, queries, and pose translation.
// Included by physics.cpp after PhysicsScene::State.
bool PhysicsScene::supports_native_vehicle() const {
    return state->vehicle_api!=nullptr;
}
void PhysicsScene::create_native_vehicle(std::size_t index,
    NorthStarVehicleRig const& rig,float yaw) {
    if(!state->vehicle_api)
        throw std::runtime_error("Selected engine.physics provider lacks Jolt native vehicle extension");
    if(index>=state->snapshot.objects.size() ||
       !state->snapshot.objects[index].node.collision ||
       scene_pawn::is_pawn(state->snapshot,state->snapshot.objects[index]) ||
       state->snapshot.objects[index].mass!=0.f)
        throw std::invalid_argument("Native vehicle must own a collidable, static authored entity");
    if(!state->vehicle_api->create(state->world,
        static_cast<std::uint32_t>(index),&rig,yaw))
        throw state->module.error("Jolt cannot construct native vehicle");
    state->resident_mask.at(index)=1;
    state->native_vehicles.insert(static_cast<std::uint32_t>(index));
}
void PhysicsScene::destroy_native_vehicle(std::size_t index) {
    if(!state->vehicle_api || index>=state->snapshot.objects.size() ||
       !state->vehicle_api->destroy(state->world,
        static_cast<std::uint32_t>(index)))
        throw state->module.error("Cannot destroy Jolt native vehicle");
    state->native_vehicles.erase(static_cast<std::uint32_t>(index));
}
void PhysicsScene::native_vehicle_controls(std::size_t index,float throttle,
    float steering,float brake,float handbrake) {
    if(!state->vehicle_api ||
       !state->vehicle_api->controls(state->world,
            static_cast<std::uint32_t>(index),throttle,steering,brake,handbrake))
        throw state->module.error("Native Jolt vehicle controls failed");
}
bool PhysicsScene::supports_native_vehicle_interpolation() const noexcept {
    return state->vehicle_frame_api!=nullptr;
}
NorthStarPhysicsVehiclePose PhysicsScene::native_vehicle_render_pose(
    std::size_t index) const {
    if(!state->vehicle_frame_api)return native_vehicle_pose(index);
    NorthStarPhysicsVehiclePose out{};out.size=sizeof(out);
    float alpha=0.f;std::uint64_t tick=0;
    if(index>UINT32_MAX||
       !state->vehicle_frame_api->interpolated_pose(state->world,
            static_cast<std::uint32_t>(index),&out,&alpha,&tick) ||
       out.size<sizeof(out)||!std::isfinite(alpha)||
       alpha<0.f||alpha>1.f)
        throw state->module.error("Invalid interpolated native vehicle pose");
    return out;
}
NorthStarPhysicsVehiclePose PhysicsScene::native_vehicle_pose(std::size_t index) const {
    NorthStarPhysicsVehiclePose out{};out.size=sizeof(out);
    if(!state->vehicle_api ||
       !state->vehicle_api->pose(state->world,
            static_cast<std::uint32_t>(index),&out) ||
       out.size<sizeof(out))
        throw state->module.error("Native Jolt vehicle pose unavailable");
    return out;
}
NorthStarVehicleWheelState PhysicsScene::native_vehicle_wheel(std::size_t index,
    std::uint32_t wheel) const {
    NorthStarVehicleWheelState out{};out.size=sizeof(out);
    if(!state->vehicle_api ||
       !state->vehicle_api->wheel(state->world,
            static_cast<std::uint32_t>(index),wheel,&out) ||
       out.size<sizeof(out))
        throw state->module.error("Native Jolt wheel telemetry unavailable");
    return out;
}
bool PhysicsScene::supports_vehicle_occupants() const noexcept {
    return state->vehicle_occupants_api!=nullptr;
}
bool PhysicsScene::vehicle_occupant_attached(std::size_t pawn) const {
    if(!state->vehicle_occupants_api||pawn>UINT32_MAX)
        return false;
    auto const result=state->vehicle_occupants_api->attached(state->world,
        static_cast<std::uint32_t>(pawn));
    if(result<0)throw std::out_of_range("Invalid physics occupant index");
    return result!=0;
}
void PhysicsScene::attach_vehicle_occupant(std::size_t vehicle,
    std::size_t pawn,Vector3 local,float yaw) {
    if(!state->vehicle_occupants_api)
        throw std::runtime_error("Physics provider lacks occupant attachment ABI");
    if(vehicle>UINT32_MAX||pawn>UINT32_MAX||
       vehicle>=state->snapshot.objects.size()||
       pawn>=state->snapshot.objects.size()||
       !state->native_vehicles.count(static_cast<std::uint32_t>(vehicle))||
       state->snapshot.objects[pawn].mass<=0.f ||
       !std::isfinite(local.x)||!std::isfinite(local.y)||
       !std::isfinite(local.z)||!std::isfinite(yaw))
        throw std::invalid_argument("Invalid physical passenger mount");
    float const offset[3]={local.x,local.y,local.z};
    if(!state->vehicle_occupants_api->attach(state->world,
        static_cast<std::uint32_t>(vehicle),
        static_cast<std::uint32_t>(pawn),offset,yaw))
        throw state->module.error("Vehicle physical attachment failed");
    state->read_poses(); // immediate scene/physics agreement after attach
}
Vector3 PhysicsScene::exit_vehicle_occupant(std::size_t pawn,Vector3 world_exit) {
    if(!state->vehicle_occupants_api||pawn>UINT32_MAX||
       !std::isfinite(world_exit.x)||!std::isfinite(world_exit.y)||
       !std::isfinite(world_exit.z))
        throw std::invalid_argument("Invalid vehicle physical egress");
    float const xyz[3]={world_exit.x,world_exit.y,world_exit.z};
    float velocity[3]{};
    if(!state->vehicle_occupants_api->exit(state->world,
        static_cast<std::uint32_t>(pawn),xyz,velocity))
        throw state->module.error("Vehicle exit rejected by Jolt");
    state->read_poses(); // no one-frame stale collider/visual after exit
    return {velocity[0],velocity[1],velocity[2]};
}
std::uint32_t PhysicsScene::native_vehicle_wheel_count(std::size_t index) const {
    return state->vehicle_api?
        state->vehicle_api->wheel_count(state->world,static_cast<std::uint32_t>(index)):0u;
}
