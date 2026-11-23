// An authored 73-frame NorthStar YCD is evaluated in the physics-origin
// frame. The first .26s preserves the exact Jolt physical pose; the last
// authored frame alone can return collision authority to the Pawn.
auto const recovery_clip=rig.clips.find(play.getup_reference);
if(recovery_clip==rig.clips.end()) {
    (void)physics->set_ragdoll_recovery(ragdoll_actor,false);
    play.ragdoll_recovery.interrupt_getup();
    play.getup_active=false;
    play.getup_from_pose.clear();
    (void)play.ragdoll.sample(*physics,rig.skeleton,
                              pose,rig_to_world,1.f);
}else {
    const auto& clip=recovery_clip->second;
    const float duration=clip.frames>1 &&clip.sample_rate>0.f?
        float(clip.frames-1)/clip.sample_rate:0.f;
    if(duration<=.2f ||duration>12.f) {
        (void)physics->set_ragdoll_recovery(ragdoll_actor,false);
        play.ragdoll_recovery.interrupt_getup();
        play.getup_active=false;
        play.getup_from_pose.clear();
        (void)play.ragdoll.sample(*physics,rig.skeleton,
                                  pose,rig_to_world,1.f);
    }else {
        if(!paused)play.getup_seconds=std::min(
            duration,play.getup_seconds+std::max(0.f,delta));
        pose.sample(rig.skeleton,clip,play.getup_seconds,true);
        if(play.getup_from_pose.size()==rig.skeleton.joints.size() &&
           play.getup_seconds<.26f) {
            auto target=pose.local_transforms();
            auto const t=std::clamp(play.getup_seconds/.26f,0.f,1.f);
            const float alpha=t*t*(3.f-2.f*t);
            for(std::size_t k=0;k<target.size();++k) {
                const auto& from=play.getup_from_pose[k];
                target[k].position=from.position+
                    (target[k].position-from.position)*alpha;
                target[k].rotation=math::slerp(
                    from.rotation,target[k].rotation,alpha);
                target[k].scale=from.scale+
                    (target[k].scale-from.scale)*alpha;
            }
            pose.set_local_transforms(rig.skeleton,target,
                                     std::vector<std::uint8_t>(target.size(),1));
        }
        // Keep the physical head and all kinematic body segments in the
        // exact same pose as the animated skin for each recovery frame.
        bool const synchronized=play.ragdoll.drive_recovery_pose(
            *physics,rig.skeleton,pose,rig_to_world);
        if(!synchronized) {
            (void)physics->set_ragdoll_recovery(ragdoll_actor,false);
            play.ragdoll_recovery.interrupt_getup();
            play.getup_active=false;
            play.getup_reference.clear();
            play.getup_from_pose.clear();
            northstarcpp::diagnostics::console::logf(
                "[WARN] [engine.endorphin] recovery bone sync rejected\\n");
            (void)play.ragdoll.sample(
                *physics,rig.skeleton,pose,rig_to_world,1.f);
        } else if(!paused &&play.getup_seconds>=duration-1.e-4f) {
            // A natural full-length clip: only at final frame hand back
            // the collision ownership of the original dynamic Pawn.
            const auto& pawn=physics->scene().objects[*ragdoll_pawn_index];
            const Vector3 target={
                play.getup_target_feet.x+
                    pawn.position.x-play.getup_pawn_origin.x,
                play.getup_target_feet.y+
                    pawn.position.y-play.getup_pawn_origin.y,
                play.getup_target_feet.z+
                    pawn.position.z-play.getup_pawn_origin.z
            };
            if(physics->restore_ragdoll_motor(
                   ragdoll_actor,*ragdoll_pawn_index,target)) {
                if(!play.ragdoll.stop(*physics))
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.endorphin] ragdoll teardown failed\n");
                play.ragdoll_recovery.finish_getup(true,true);
                physics->clear_ragdoll_request(ragdoll_actor);
                play.base_pose=pose.local_transforms();
                play.getup_active=false;
                play.getup_reference.clear();
                play.getup_from_pose.clear();
                play.ragdoll_chest_valid=false;
                play.ragdoll_skinned_frames=0;
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin] entity=%llu"
                    " phase=getup_complete final_frame=%u"
                    " motor=Jolt/Player target=(%.3f,%.3f,%.3f)\n",
                    static_cast<unsigned long long>(ragdoll_actor),
                    clip.frames-1,target.x,target.y,target.z);
            }else {
                // Do not hand ownership to the motor if a moving obstacle
                // blocks the candidate *at the actual completion frame*.
                play.getup_active=false;
                play.getup_from_pose.clear();
                play.getup_reference.clear();
                (void)physics->set_ragdoll_recovery(ragdoll_actor,false);
                play.ragdoll_recovery.interrupt_getup();
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.endorphin] entity=%llu"
                    " get-up interrupted: final capsule clearance blocked\n",
                    static_cast<unsigned long long>(ragdoll_actor));
                (void)play.ragdoll.sample(*physics,rig.skeleton,
                                          pose,rig_to_world,1.f);
            }
        }
    }
}
