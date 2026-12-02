// Native Endorphin get-up policy; no mutation of Jolt bodies here.
// The last physical pose is sampled into a real YCD get-up with a
// non-teleporting initial cross-fade. Only the last authored frame
// may request physical motor reattachment.
static endorphin::RecoveryObservation endorphin_observe_recovery(
    std::vector<NorthStarRagdollPartPose> const& bodies,
    std::uint32_t support,std::uint32_t orientation,
    math::float3 const& local_forward,math::float3 const& local_right,
    std::optional<Vector3> ground,float dt,
    math::float4& previous_chest,bool& has_previous) {
    endorphin::RecoveryObservation observation{};
    if(support>=bodies.size()||orientation>=bodies.size())return observation;
    auto const& pelvis=bodies[support],&chest=bodies[orientation];
    const auto* v=pelvis.velocity;
    observation.linear_speed_mps=std::hypot(v[0],v[1],v[2]);
    for(auto const& part:bodies) {
        const auto speed=std::hypot(part.velocity[0],part.velocity[1],part.velocity[2]);
        if(!std::isfinite(speed)){
            observation.linear_speed_mps=100.f;return observation;
        }
        observation.linear_speed_mps=std::max(observation.linear_speed_mps,speed);
    }
    auto const chest_q=math::float4{chest.rotation[0],chest.rotation[1],
                                  chest.rotation[2],chest.rotation[3]};
    auto const rotation=math::quaternion(chest_q).normalize();
    if(!rotation.valid() ||!std::isfinite(observation.linear_speed_mps))
        return observation;
    auto const matrix=math::create_matrix(rotation,{0.f,0.f,0.f});
    auto const forward=matrix.transform_direction(local_forward);
    auto const right=matrix.transform_direction(local_right);
    observation.forward_y=forward.y;
    observation.right_y=right.y;
    if(has_previous &&dt>1.e-5f) {
        const float dot=std::abs(
            previous_chest.x*chest_q.x+
            previous_chest.y*chest_q.y+
            previous_chest.z*chest_q.z+
            previous_chest.w*chest_q.w);
        observation.angular_speed_radps=
            2.f*std::acos(std::clamp(dot,0.f,1.f))/dt;
    } else observation.angular_speed_radps=100.f;
    previous_chest=chest_q;
    has_previous=true;
    if(ground) {
        observation.pelvis_height_m=pelvis.position[1]-ground->y;
        observation.spine_height_m=chest.position[1]-ground->y;
        observation.ground_contact=
            observation.pelvis_height_m>-.05f &&
            observation.pelvis_height_m<.72f;
    }
    return observation;
}
