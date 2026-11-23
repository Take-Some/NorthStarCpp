// Native Endorphin get-up policy; no mutation of Jolt bodies here.
// The last physical pose is sampled into a real YCD get-up with a
// non-teleporting initial cross-fade. Only the last authored frame
// may request physical motor reattachment.
static std::string endorphin_getup_reference(
    endorphin::GetUpPose pose) {
    const char* role="getup_back";
    switch(pose) {
        case endorphin::GetUpPose::Front: role="getup_front";break;
        case endorphin::GetUpPose::Back: role="getup_back";break;
        case endorphin::GetUpPose::Left: role="getup_left";break;
        case endorphin::GetUpPose::Right:role="getup_right";break;
    }
    // These are original NorthStar authored YCD curves, not game extracts.
    return std::string("characters/abby/animations/")+
           role+".ycd@"+role;
}
static endorphin::RecoveryObservation endorphin_observe_recovery(
    std::vector<NorthStarRagdollPartPose> const& bodies,
    std::optional<Vector3> ground,float dt,
    math::float4& previous_chest,bool& has_previous) {
    endorphin::RecoveryObservation observation{};
    if(bodies.size()<16)return observation;
    auto const& pelvis=bodies[9],&chest=bodies[3];
    const auto* v=pelvis.velocity;
    observation.linear_speed_mps=std::hypot(v[0],v[1],v[2]);
    auto const chest_q=math::float4{chest.rotation[0],chest.rotation[1],
                                  chest.rotation[2],chest.rotation[3]};
    auto const rotation=math::quaternion(chest_q).normalize();
    if(!rotation.valid() ||!std::isfinite(observation.linear_speed_mps))
        return observation;
    auto const matrix=math::create_matrix(rotation,{0.f,0.f,0.f});
    auto const forward=matrix.transform_direction({0.f,0.f,1.f});
    auto const right=matrix.transform_direction({1.f,0.f,0.f});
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
