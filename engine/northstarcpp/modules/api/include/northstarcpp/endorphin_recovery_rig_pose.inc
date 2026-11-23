bool drive_recovery_pose(PhysicsScene const& physics,
    Skeleton const& skeleton,SkeletonPose const& pose,
    math::float4x4 const& rig_to_world) const {
    if(!active_ ||pose.joints_world().size()!=skeleton.joints.size())
        return false;
    std::vector<NorthStarRagdollPartPose> bodies;
    bodies.reserve(joints_.size());
    for(auto const joint:joints_) {
        auto world=pose.joints_world()[joint]*rig_to_world;
        for(int row=0;row<3;++row) {
            float length=0;
            for(int col=0;col<3;++col)
                length+=world.elements[row][col]*world.elements[row][col];
            length=std::sqrt(length);
            if(!std::isfinite(length)||length<1.e-6f)return false;
            for(int col=0;col<3;++col)world.elements[row][col]/=length;
        }
        const auto q=math::quaternion(world).normalize();
        if(!q.valid())return false;
        NorthStarRagdollPartPose sample{};
        sample.position[0]=world.elements[3][0];
        sample.position[1]=world.elements[3][1];
        sample.position[2]=world.elements[3][2];
        sample.rotation[0]=q.x;sample.rotation[1]=q.y;
        sample.rotation[2]=q.z;sample.rotation[3]=q.w;
        bodies.push_back(sample);
    }
    return physics.submit_ragdoll_recovery_pose(actor_,bodies);
}
