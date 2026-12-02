// Active ragdoll uses Jolt constraint motors, never writes body transforms.
static void disable_endorphin_muscles_internal(j::Ragdoll& ragdoll) {
    for(size_t i=0;i<ragdoll.GetConstraintCount();++i) {
        auto* c=ragdoll.GetConstraint(static_cast<int>(i));
        if(c->GetSubType()!=j::EConstraintSubType::SwingTwist)continue;
        auto* joint=static_cast<j::SwingTwistConstraint*>(c);
        joint->SetSwingMotorState(j::EMotorState::Off);
        joint->SetTwistMotorState(j::EMotorState::Off);
    }
}
static bool valid_endorphin_muscle(NorthStarRagdollMuscle const& m) {
    return std::isfinite(m.frequency_hz)&&m.frequency_hz>=.1f&&m.frequency_hz<=20.f&&
        std::isfinite(m.damping_ratio)&&m.damping_ratio>=.05f&&m.damping_ratio<=3.f&&
        std::isfinite(m.torque_nm)&&m.torque_nm>=0.f&&m.torque_nm<=1000.f&&
        std::isfinite(m.swing_normal_rad)&&m.swing_normal_rad>=0.f&&m.swing_normal_rad<=3.14f&&
        std::isfinite(m.swing_plane_rad)&&m.swing_plane_rad>=0.f&&m.swing_plane_rad<=3.14f&&
        std::isfinite(m.twist_min_rad)&&m.twist_min_rad>=-3.14f&&m.twist_min_rad<=0.f&&
        std::isfinite(m.twist_max_rad)&&m.twist_max_rad>=0.f&&m.twist_max_rad<=3.14f;
}
int configure_endorphin_muscles(void* context,uint64_t actor,
    NorthStarRagdollMuscle const* muscles,uint32_t count) {
    return guarded([&] {
        if(!context||!muscles)throw std::invalid_argument("Missing muscle profile");
        auto& w=*static_cast<World*>(context);
        auto it=w.ragdolls.find(actor);
        if(it==w.ragdolls.end()||count!=it->second->GetBodyCount()||
           w.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Invalid muscle rig");
        auto& rag=*it->second;
        if(rag.GetConstraintCount()!=count-1)
            throw std::invalid_argument("Unsupported muscle topology");
        for(uint32_t i=0;i<count;++i)
            if(!valid_endorphin_muscle(muscles[i]))
                throw std::invalid_argument("Invalid muscle parameters");
        for(uint32_t i=1;i<count;++i)
            if(rag.GetConstraint(i-1)->GetSubType()!=j::EConstraintSubType::SwingTwist)
                throw std::invalid_argument("Unsupported muscle joint");
        w.ragdoll_muscles[actor]=std::vector<NorthStarRagdollMuscle>(muscles,muscles+count);
        disable_endorphin_muscles_internal(rag);
        w.ragdoll_motor_ttl.erase(actor);
        const bool anatomical=std::any_of(muscles+1,muscles+count,[](auto const& m){
            return m.swing_normal_rad<=.08f&&m.swing_plane_rad<=.08f;
        });
        for(uint32_t i=1;i<count;++i){
            auto& c=*static_cast<j::SwingTwistConstraint*>(rag.GetConstraint(i-1));
            auto const& m=muscles[i];
            c.SetNormalHalfConeAngle(m.swing_normal_rad);
            c.SetPlaneHalfConeAngle(m.swing_plane_rad);
            c.SetTwistMinAngle(m.twist_min_rad);
            c.SetTwistMaxAngle(m.twist_max_rad);
            // Passive anatomical joints must remain constrained even after
            // motors turn off and during high-energy ground impacts.
            if(anatomical){
                c.SetNumVelocityStepsOverride(std::max(48u,c.GetNumVelocityStepsOverride()));
                c.SetNumPositionStepsOverride(std::max(64u,c.GetNumPositionStepsOverride()));
                c.SetMaxFrictionTorque(std::clamp(m.torque_nm*.05f,.15f,6.f));
            }
            c.GetSwingMotorSettings()=j::MotorSettings(m.frequency_hz,m.damping_ratio);
            c.GetTwistMotorSettings()=j::MotorSettings(m.frequency_hz,m.damping_ratio);
            c.GetSwingMotorSettings().SetTorqueLimit(0.f);
            c.GetTwistMotorSettings().SetTorqueLimit(0.f);
        }
    });
}
int drive_endorphin_muscles(void* context,uint64_t actor,
    NorthStarRagdollMotorTarget const* targets,uint32_t count) {
    return guarded([&] {
        if(!context||!targets)throw std::invalid_argument("Missing motor targets");
        auto& w=*static_cast<World*>(context);
        auto it=w.ragdolls.find(actor);
        auto m=w.ragdoll_muscles.find(actor);
        if(it==w.ragdolls.end()||m==w.ragdoll_muscles.end()||
           count!=it->second->GetBodyCount()||count!=m->second.size()||
           w.recovering_ragdolls.count(actor))
            throw std::invalid_argument("Motor rig not configured or recovering");
        auto& rag=*it->second;
        for(uint32_t i=0;i<count;++i){
            auto const& t=targets[i];
            float norm=0.f;
            for(float v:t.rotation){if(!std::isfinite(v))throw std::invalid_argument("Nonfinite target");norm+=v*v;}
            if(!std::isfinite(t.strength)||t.strength<0.f||t.strength>1.f||
               norm<.98f||norm>1.02f)throw std::invalid_argument("Invalid motor target");
        }
        bool powered=false;
        for(uint32_t i=1;i<count;++i){
            auto& c=*static_cast<j::SwingTwistConstraint*>(rag.GetConstraint(i-1));
            auto const& t=targets[i];
            auto const& muscle=m->second[i];
            const auto torque=muscle.torque_nm*t.strength;
            if(torque<=.0001f){
                c.SetSwingMotorState(j::EMotorState::Off);
                c.SetTwistMotorState(j::EMotorState::Off);continue;
            }
            // A hinge's signed anatomical interval is not circular. The
            // generic shortest-quaternion clamp may select maximum flexion
            // for a reverse-extension command (e.g. -1.2 rad -> +2.4 rad).
            // Clamp its signed angle before submitting to the Jolt solver.
            auto target=j::Quat(t.rotation[0],t.rotation[1],
                                t.rotation[2],t.rotation[3]).Normalized();
            if(muscle.swing_normal_rad<=.08f&&muscle.swing_plane_rad<=.08f){
                auto local=(c.GetConstraintToBody1().Conjugated()*target*
                    c.GetConstraintToBody2()).Normalized();
                j::Quat swing,twist;
                local.GetSwingTwist(swing,twist);
                if(twist.GetW()<0.f)twist=-twist;
                const float angle=2.f*std::atan2(twist.GetX(),twist.GetW());
                const float limited=std::clamp(angle,muscle.twist_min_rad,muscle.twist_max_rad);
                c.SetTargetOrientationCS((swing*j::Quat::sRotation(j::Vec3::sAxisX(),limited)).Normalized());
            }else c.SetTargetOrientationBS(target);
            // Three motor axes share a conservative torque budget.
            c.GetSwingMotorSettings().SetTorqueLimit(torque*.57735027f);
            c.GetTwistMotorSettings().SetTorqueLimit(torque*.57735027f);
            c.SetSwingMotorState(j::EMotorState::Position);
            c.SetTwistMotorState(j::EMotorState::Position);
            powered=true;
        }
        if(powered){w.ragdoll_motor_ttl[actor]=.25f;rag.Activate();}
        else w.ragdoll_motor_ttl.erase(actor);
    });
}
int disable_endorphin_muscles(void* context,uint64_t actor) {
    return guarded([&] {
        if(!context)throw std::invalid_argument("Invalid muscle world");
        auto& w=*static_cast<World*>(context);
        auto it=w.ragdolls.find(actor);
        if(it==w.ragdolls.end())throw std::invalid_argument("Unknown ragdoll");
        disable_endorphin_muscles_internal(*it->second);
        w.ragdoll_motor_ttl.erase(actor);
    });
}
const NorthStarPhysicsActiveRagdollApi endorphin_active_api{
    NORTHSTARCPP_PHYSICS_ACTIVE_RAGDOLL_ABI,sizeof(NorthStarPhysicsActiveRagdollApi),
    configure_endorphin_muscles,drive_endorphin_muscles,disable_endorphin_muscles
};
