bool drive_recovery_pose(PhysicsScene const& physics,
    Skeleton const& skeleton,SkeletonPose& pose,
    math::float4x4 const& rig_to_world,float& correction_m,bool allow_correction=true) const {
    if(!active_ ||pose.joints_world().size()!=skeleton.joints.size())
        return false;
    correction_m=0.f;
    auto candidate=pose;
    auto build=[&](){
    std::vector<NorthStarRagdollPartPose> bodies;
    bodies.reserve(joints_.size());
    for(auto const joint:joints_) {
        auto world=candidate.joints_world()[joint]*rig_to_world;
        for(int row=0;row<3;++row) {
            float length=0;
            for(int col=0;col<3;++col)
                length+=world.elements[row][col]*world.elements[row][col];
            length=std::sqrt(length);
            if(!std::isfinite(length)||length<1.e-6f)return std::vector<NorthStarRagdollPartPose>{};
            for(int col=0;col<3;++col)world.elements[row][col]/=length;
        }
        auto q=math::quaternion(world).normalize();q.conjugate();
        if(!q.valid())return std::vector<NorthStarRagdollPartPose>{};
        NorthStarRagdollPartPose sample{};
        sample.position[0]=world.elements[3][0];
        sample.position[1]=world.elements[3][1];
        sample.position[2]=world.elements[3][2];
        sample.rotation[0]=q.x;sample.rotation[1]=q.y;
        sample.rotation[2]=q.z;sample.rotation[3]=q.w;
        bodies.push_back(sample);
    }
    return bodies;
    };
    auto bodies=build();
    if(bodies.size()!=joints_.size())return false;
    math::float4x4 inverse;
    if(!inverse.try_invert(rig_to_world))return false;
    for(unsigned pass=0;pass<4;++pass){
        auto clearance=physics.probe_ragdoll_recovery(actor_,bodies);
        if(!clearance||clearance->blocked||!std::isfinite(clearance->depth_m)||
           !std::isfinite(clearance->upward_correction_m))return false;
        if(clearance->depth_m<=.005f){
            if(!physics.submit_ragdoll_recovery_pose(actor_,bodies))return false;
            pose=std::move(candidate);
            return true;
        }
        if(!allow_correction||clearance->upward_correction_m<=0||
           correction_m+clearance->upward_correction_m>.36f)return false;
        correction_m+=clearance->upward_correction_m;
        auto local=candidate.local_transforms();
        auto shift=inverse.transform_direction({0,clearance->upward_correction_m,0});
        for(std::size_t j=0;j<local.size();++j)
            if(skeleton.joints[j].parent<0)local[j].position+=shift;
        candidate.set_local_transforms(skeleton,local,
            std::vector<std::uint8_t>(local.size(),1),true);
        if(!enforce_bind_geometry(skeleton,candidate,rig_to_world))return false;
        bodies=build();
        if(bodies.size()!=joints_.size())return false;
    }
    return false;
}
