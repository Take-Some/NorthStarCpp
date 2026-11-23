// Jolt-owned seat attachments; a seated pawn is not independently simulated.
struct MountedOccupant {std::uint32_t vehicle; j::Vec3 local; float yaw;};
std::unordered_map<std::uint32_t,MountedOccupant> mounted_occupants;
bool occupant_attached(std::uint32_t pawn)const noexcept{
    return mounted_occupants.count(pawn)!=0;
}
void sync_mounted_occupants(){
    auto& iface=physics.GetBodyInterface();
    for(auto const& [pawn,m]:mounted_occupants){
        if(pawn>=bodies.size()||m.vehicle>=bodies.size())continue;
        auto const& car=bodies[m.vehicle];auto const& rider=bodies[pawn];
        if(!car.alive||!car.resident||!rider.alive)continue;
        const auto rotation=iface.GetRotation(car.id);
        const auto offset=rotation*m.local;
        const auto forward=rotation.RotateAxisZ();
        const float yaw=std::atan2(forward.GetX(),forward.GetZ())+m.yaw;
        const j::RVec3 center=iface.GetPosition(car.id)+offset+
            j::Vec3(0.f,rider.half,0.f);
        iface.SetPositionAndRotation(rider.id,center,
            j::Quat::sRotation(j::Vec3::sAxisY(),yaw),
            j::EActivation::DontActivate);
    }
}
void mount_vehicle_occupant(std::uint32_t vehicle,std::uint32_t pawn,
    const float seat[3],float yaw){
    if(!seat||vehicle>=bodies.size()||pawn>=bodies.size()||pawn==vehicle||
       !vehicles.count(vehicle)||!bodies[vehicle].alive||
       !bodies[vehicle].resident||!bodies[pawn].alive||
       !bodies[pawn].resident||!bodies[pawn].collision_enabled||
       bodies[pawn].is_static||mounted_occupants.count(pawn)||
       mounted_occupants.size()>=256u||!std::isfinite(yaw)||
       std::abs(yaw)>6.283186f)
        throw std::invalid_argument("Invalid vehicle occupant attachment");
    for(int i=0;i<3;++i)if(!std::isfinite(seat[i])||std::abs(seat[i])>10000.f)
        throw std::invalid_argument("Invalid seat offset");
    auto& iface=physics.GetBodyInterface();
    iface.RemoveBody(bodies[pawn].id); // collision-free while physically seated
    try {
    bodies[pawn].resident=false;

    mounted_occupants.emplace(pawn,MountedOccupant{vehicle,
        j::Vec3(seat[0],seat[1]-bodies[vehicle].half,seat[2]),yaw});
    sync_mounted_occupants();
    } catch(...) {
        mounted_occupants.erase(pawn);
        iface.AddBody(bodies[pawn].id,j::EActivation::Activate);
        bodies[pawn].resident=true;
        throw;
    }
    ai_motor_intents.erase(pawn);
}
void exit_vehicle_occupant(std::uint32_t pawn,
    const float xyz[3],float velocity[3]){
    auto it=mounted_occupants.find(pawn);
    if(it==mounted_occupants.end()||!xyz||!velocity||
       pawn>=bodies.size()||it->second.vehicle>=bodies.size())
        throw std::invalid_argument("Unknown Jolt seat occupant");
    for(int n=0;n<3;++n)
        if(!std::isfinite(xyz[n])||std::abs(xyz[n])>1.e7f)
            throw std::invalid_argument("Invalid vehicle egress");
    auto& iface=physics.GetBodyInterface();
    auto& rider=bodies[pawn];
    auto const& car=bodies[it->second.vehicle];
    if(!car.alive||!car.resident||!rider.alive||rider.resident)
        throw std::runtime_error("Stale vehicle occupant");
    // Egress tests the complete authored shape (capsule, box or compound)
    // using Jolt's exact narrowphase, not a bounding sphere.
    const auto target=j::RVec3(xyz[0],xyz[1]+rider.half+.015f,xyz[2]);
    auto shape=iface.GetShape(rider.id);
    if(!shape)throw std::runtime_error("Missing physical Pawn shape");
    j::CollideShapeSettings overlap_settings;
    overlap_settings.mMaxSeparationDistance=0.f;
    j::AnyHitCollisionCollector<j::CollideShapeCollector> overlaps;
    j::IgnoreSingleBodyFilter ignore_rider(rider.id);
    physics.GetNarrowPhaseQuery().CollideShape(shape.GetPtr(),
        j::Vec3::sReplicate(1.f),
        j::RMat44::sRotationTranslation(iface.GetRotation(rider.id),target),
        overlap_settings,target,overlaps,{}, {},ignore_rider);
    if(overlaps.HadHit())
        throw std::runtime_error("Vehicle exit overlaps another collider");

    const auto v=iface.GetLinearVelocity(car.id);
    const auto w=iface.GetAngularVelocity(car.id);
    const auto inherited=v+w.Cross(j::Vec3(target-iface.GetPosition(car.id)));
    iface.SetPositionAndRotation(rider.id,target,
        iface.GetRotation(rider.id),j::EActivation::DontActivate);
    iface.SetLinearAndAngularVelocity(rider.id,inherited,j::Vec3::sZero());
    iface.AddBody(rider.id,j::EActivation::Activate);
    rider.resident=true;
    for(int n=0;n<3;++n)velocity[n]=inherited[n];
    mounted_occupants.erase(it);
    player_city_base.reset();
    player_city_grace_seconds=0.f;
}
