// Optional physics extension: all calls stay on the physics owner thread.
int attach_vehicle_occupant(void* world,std::uint32_t vehicle,
    std::uint32_t pawn,const float local[3],float yaw){
    return guarded([&]{
        if(!world)throw std::invalid_argument("Missing vehicle attachment world");
        static_cast<World*>(world)->mount_vehicle_occupant(vehicle,pawn,local,yaw);
    });
}
int exit_vehicle_occupant(void* world,std::uint32_t pawn,
    const float xyz[3],float out_velocity[3]){
    return guarded([&]{
        if(!world)throw std::invalid_argument("Missing vehicle egress world");
        static_cast<World*>(world)->exit_vehicle_occupant(pawn,xyz,out_velocity);
    });
}
int vehicle_occupant_attached(void* world,std::uint32_t pawn){
    if(!world)return -1;
    auto const* w=static_cast<World const*>(world);
    if(pawn>=w->bodies.size()||!w->bodies[pawn].alive)return -1;
    return w->occupant_attached(pawn)?1:0;
}
const NorthStarPhysicsVehicleOccupantsApi vehicle_occupants_api{
    NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_ABI,
    sizeof(NorthStarPhysicsVehicleOccupantsApi),
    attach_vehicle_occupant,exit_vehicle_occupant,vehicle_occupant_attached
};
