// Called after the native YCD pose is sampled, at the simulation barrier.
// Ragdoll may be replaced by animation only after a stable grounded pose,
// validated Pawn volume and a genuine NorthStar-authored YCD are present.
if(physical_ragdoll &&!play.getup_active &&
   play.ragdoll_profile.support!=endorphin::no_segment) {
    auto physical=physics->ragdoll_pose(ragdoll_actor,play.ragdoll.part_count());
    if(physical &&play.ragdoll_profile.support<physical->size() &&
       play.ragdoll_profile.orientation<physical->size()) {
        auto const& hip=(*physical)[play.ragdoll_profile.support];
        auto const hip_world=Vector3{
            hip.position[0],hip.position[1],hip.position[2]};
        const float speed=std::hypot(
            hip.velocity[0],hip.velocity[1],
            hip.velocity[2]);
        std::optional<Vector3> candidate;
        if(speed<.55f)
            candidate=physics->plan_ragdoll_getup(
                ragdoll_actor,*ragdoll_pawn_index,hip_world);
        auto observation=endorphin_observe_recovery(
            *physical,play.ragdoll_profile.support,play.ragdoll_profile.orientation,
            play.ragdoll_forward,play.ragdoll_right,candidate,delta,
            play.ragdoll_previous_chest,play.ragdoll_chest_valid);
        play.ragdoll_recovery.update(observation,delta);
        if(physics->ragdoll_getup_requested(ragdoll_actor) &&
           play.ragdoll_skinned_frames%35==0)
            northstarcpp::diagnostics::console::logf(
                "[QA] [engine.endorphin.getup] entity=%llu"
                " phase=%u speed=%.4f angular=%.4f"
                " pelvis_height=%.4f floor=%u"
                " forward_y=%.3f right_y=%.3f quiet=%.3f\n",
                static_cast<unsigned long long>(ragdoll_actor),
                unsigned(play.ragdoll_recovery.phase()),
                observation.linear_speed_mps,observation.angular_speed_radps,
                observation.pelvis_height_m,unsigned(bool(candidate)),
                observation.forward_y,observation.right_y,
                play.ragdoll_recovery.quiet_seconds());
        if(physics->ragdoll_getup_requested(ragdoll_actor) &&
           play.ragdoll_recovery.phase()==endorphin::Phase::AwaitingGetUp &&
           candidate) {
            auto const& ref=play.ragdoll_profile.recovery[
                static_cast<unsigned>(play.ragdoll_recovery.getup_pose())];
            auto clip=rig.clips.find(ref);
            if(!ref.empty() &&clip==rig.clips.end() &&
               !rig.invalid_clips.count(ref)) {
                try {
                    auto const at=ref.rfind('@');
                    auto loaded=load_skeletal_clips(
                        *state->project_assets,ref.substr(0,at),
                        {ref.substr(at+1)},rig.skeleton);
                    if(loaded.size()!=1 ||loaded[0].frames<40 ||
                       loaded[0].sample_rate<10.f ||loaded[0].joints.empty())
                        throw std::runtime_error("Invalid authored get-up clip");
                    clip=rig.clips.emplace(ref,std::move(loaded.front())).first;
                }catch(std::exception const& error) {
                    rig.invalid_clips.insert(ref);
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.endorphin] get-up YCD %s: %s\n",
                        ref.c_str(),error.what());
                }
            }
            if(!ref.empty() &&clip!=rig.clips.end() &&
               play.ragdoll.sample(*physics,rig.skeleton,pose,
                                    rig_to_world,1.f) &&
               physics->set_ragdoll_recovery(ragdoll_actor,true) &&
               play.ragdoll_recovery.begin_getup(true,true)) {
                play.getup_reference=ref;
                play.getup_seconds=0.f;
                play.getup_target_feet=*candidate;
                play.getup_pawn_origin=
                    physics->scene().objects[*ragdoll_pawn_index].position;
                play.getup_from_pose=pose.local_transforms();
                play.getup_from_aligned=false;
                play.getup_active=true;
                play.visual_root_valid=false;
                play.ragdoll_missing_getup_reported=false;
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin] entity=%llu"
                    " phase=getup_begin clip=%s target=(%.3f,%.3f,%.3f)\n",
                    static_cast<unsigned long long>(ragdoll_actor),
                    ref.c_str(),candidate->x,candidate->y,candidate->z);
            }else if((ref.empty()||rig.invalid_clips.count(ref)) &&!play.ragdoll_missing_getup_reported) {
                play.ragdoll_missing_getup_reported=true;
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.endorphin] get-up requires"
                    " authored clips matching the character's skeleton\n");
            }
        }
    }
}
