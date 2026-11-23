// Physical seat exit is a transaction owned by one engine.physics world.
// Never re-add a passenger body at its in-cabin seat pose.
runtime.bind("engine.vehicle.seats","exitSeat",[this](std::string_view json) {
    auto a=script_args(json);
    if(a.size()!=6 || !preview || !script_vehicle)
        throw std::invalid_argument("vehicle.exitSeat(vehicle,seat,entity,x,y,z)");
    auto const vehicle=static_cast<std::uint32_t>(script_index(a[0]));
    auto const ordinal=static_cast<std::uint32_t>(script_index(a[1]));
    auto const occupant=static_cast<std::uint64_t>(script_index(a[2]));
    auto const link=script_vehicle_occupant_seats.find(occupant);
    if(link==script_vehicle_occupant_seats.end() ||
       link->second.first!=vehicle||link->second.second!=ordinal ||
       script_vehicle->seat(vehicle,ordinal).occupant!=occupant)
        throw std::invalid_argument("Seat is not occupied by requested entity");
    if(!script_vehicle_native.count(vehicle) ||
       !script_entity_indices.count(occupant))
        throw std::runtime_error("Safe physical exit requires a native vehicle Pawn");
    auto const pawn=script_entity_indices.at(occupant);
    if(!preview->vehicle_occupant_attached(pawn))
        throw std::runtime_error("Entity has no physical seat attachment");
    Vector3 const destination{
        static_cast<float>(script_number(a[3])),
        static_cast<float>(script_number(a[4])),
        static_cast<float>(script_number(a[5]))};
    // Provider validates the swept egress before restoring collision.
    auto const velocity=preview->exit_vehicle_occupant(pawn,destination);
    if(preview->controlled_entity()==occupant && seat_camera_tracking.active) {
        script_yaw=fps_pose.yaw; // preserve world look direction after exit
        seat_camera_tracking.active=false;
    }
    script_vehicle->release(vehicle,ordinal,occupant);
    script_vehicle_occupant_seats.erase(link);
    return std::string("{\"vx\":")+std::to_string(velocity.x)+
        ",\"vy\":"+std::to_string(velocity.y)+
        ",\"vz\":"+std::to_string(velocity.z)+"}";
});
