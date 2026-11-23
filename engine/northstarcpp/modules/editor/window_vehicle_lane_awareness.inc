// Conservative provider-backed side/front/rear sweeps for lane changes.
// Fails closed when the vehicle/sensor/provider is absent. This is only a
// geometric clearance gate, not a replacement for predicted vehicle tracks.
bool vehicle_lane_clear(std::uint32_t index,std::uint8_t maneuver,
                        float lane_width_m) {
    if(!preview||!script_vehicle_native.count(index)||
       (maneuver!=1u&&maneuver!=2u))return false;
    auto const pose=preview->native_vehicle_pose(index);
    auto const& rig=script_vehicle_rigs.at(index);
    float const side=(maneuver==1u?-1.f:1.f);
    auto const length=std::hypot(pose.rotation[0],pose.rotation[2]);
    auto const forward_len=std::hypot(pose.rotation[6],pose.rotation[8]);
    if(length<.5f||forward_len<.5f)return false;
    auto const rx=pose.rotation[0]/length,rz=pose.rotation[2]/length;
    auto const fx=pose.rotation[6]/forward_len,fz=pose.rotation[8]/forward_len;
    float const lane_shift=std::clamp(lane_width_m,2.2f,7.f);
    Vector3 const origin{pose.x,pose.y+1.45f,pose.z};
    Vector3 const candidate{
        origin.x+side*rx*lane_shift,origin.y,
        origin.z+side*rz*lane_shift};
    auto obstacle=[&](Vector3 a,Vector3 b,float radius)->bool {
        auto const hit=preview->sweep_sphere(a,b,radius,index);
        return hit && hit->normal.y<.70f;
    };
    if(obstacle(origin,candidate,1.f))return false;
    float const speed=std::abs(pose.linear_velocity[0]*fx+
                               pose.linear_velocity[2]*fz);
    auto const driver=rig.traffic.value_or(VehicleTrafficProfile{});
    auto const headway=std::clamp(driver.headway_seconds,1.f,4.f);
    float const front_probe=std::clamp(
        driver.minimum_gap_m+speed*headway+8.f,20.f,100.f);
    float const rear_probe=std::clamp(
        driver.minimum_gap_m+15.f*headway+8.f,20.f,70.f);
    auto const front=Vector3{candidate.x+fx*front_probe,candidate.y,
                             candidate.z+fz*front_probe};
    auto const rear=Vector3{candidate.x-fx*rear_probe,candidate.y,
                            candidate.z-fz*rear_probe};
    auto sense=[&](Vector3 end,float distance)->float {
        auto hit=preview->sweep_sphere(candidate,end,1.15f,index);
        if(hit&&hit->normal.y<.7f)return distance*hit->fraction;
        return distance;
    };
    vehicle_traffic::LaneObservation lane{};
    lane.sensed=true;lane.lateral_clear=true;
    lane.vehicle_speed_mps=speed;lane.rear_closing_speed_mps=15.f;
    lane.front_gap_m=sense(front,front_probe);
    lane.rear_gap_m=sense(rear,rear_probe);
    return vehicle_traffic::safe_lane_change(lane,driver);
}
