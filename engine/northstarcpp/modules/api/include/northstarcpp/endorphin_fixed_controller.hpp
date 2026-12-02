#pragma once
#include <northstarcpp/physics.hpp>
#include <northstarcpp/endorphin_step_execution.hpp>
#include <northstarcpp/endorphin_rig_profile.hpp>
namespace northstarcpp::endorphin {
// Owns the fixed-tick state. Animation is sampled once at entry.
// Subsequent target generation, sensing and transitions are simulation-only.
struct FixedController {
    std::vector<uint32_t> parents;
    std::vector<RigProfile::SupportLimb> limbs;
    std::vector<NorthStarRagdollMotorTarget> reference;
    StepExecution step;
    float duration=0,elapsed=0,gain=1;
    bool experimental=false,servo=false,done=false,has_support=false;
    uint64_t ticks=0;
    float max_anchor_error=0,max_limit_error=0,max_target_error=0;
    uint32_t worst_anchor_part=0,worst_limit_part=0;
    bool audit_available=false,integrity_abort=false;
    unsigned consecutive_violations=0;
    void stop(PhysicsScene const& world,uint64_t actor) {
        if(done)return;
        step.abort();
        if(servo)(void)world.set_ragdoll_step_servo(actor,false);
        (void)world.disable_ragdoll_muscles(actor);
        servo=false;done=true;
    }
    bool tick(PhysicsScene const& world,uint64_t actor,float dt) {
        if(done||world.ragdoll_getup_requested(actor)||!std::isfinite(dt)||dt<=0)return false;
        if(auto audit=world.ragdoll_joint_audit(actor)){
            audit_available=true;
            bool violation=false;
            for(auto const& a:*audit){
                if(!std::isfinite(a.anchor_error_m)||!std::isfinite(a.angular_limit_error_rad)||
                    !std::isfinite(a.target_limit_error_rad))return false;
                if(a.anchor_error_m>max_anchor_error){max_anchor_error=a.anchor_error_m;worst_anchor_part=a.part;}
                if(a.angular_limit_error_rad>max_limit_error){max_limit_error=a.angular_limit_error_rad;worst_limit_part=a.part;}
                max_target_error=std::max(max_target_error,a.target_limit_error_rad);
                violation|=a.anchor_error_m>.03f||a.angular_limit_error_rad>.10f||
                    a.target_limit_error_rad>.015f;
            }
            consecutive_violations=violation?consecutive_violations+1:0;
            // An unsafe constraint state must never be promoted to a
            // successful step. Abort powered control; leave Jolt dynamics
            // authoritative. This is a fail-safe, not anatomy correction.
            if(experimental&&consecutive_violations>=3){
                integrity_abort=true;return false;
            }
        }else if(experimental){integrity_abort=true;return false;}
        const float t=std::clamp(elapsed/duration,0.f,1.f);
        auto pose=world.ragdoll_pose(actor,parents.size());
        auto mass=world.observe_ragdoll_mass(actor);
        auto contacts=world.ragdoll_contacts(actor);
        if(!pose||!mass||!contacts)return false;
        auto b=evaluate_balance(*mass,9.81f,&*contacts);
        if(!b)return false;
        if(experimental&&!limbs.empty()){
            if(step.phase==StepPhase::Idle&&t<.8f){
                if(auto plan=plan_compensating_step(*b,*pose,limbs))
                    if(auto site=world.ragdoll_step_site(actor,plan->limb.terminal,
                        {plan->target[0],plan->target[1],plan->target[2]}))
                        step.begin(*plan,*site,*pose,*b,limbs);
            }
            // This snapshot belongs to the preceding completed solver tick.
            // Do not credit a new step with elapsed time on its creation tick.
            if(servo&&step.running())step.update(dt,*b,*pose,*contacts,limbs);
        }
        const bool running=step.running();
        if(servo!=running){
            if(!world.set_ragdoll_step_servo(actor,running))return false;
            servo=running;
        }
        if(t>=1.f&&!running)return false;
        gain+=(b->muscle_scale-gain)*std::clamp(dt*12.f,0.f,1.f);
        const float strength=running?std::max(.65f,gain):(1.f-t*t*(3.f-2.f*t))*gain;
        auto targets=reference;
        auto coordination=coordinate_muscles(*b,parents);
        for(std::size_t i=1;i<targets.size();++i){
            auto& m=targets[i];
            m.strength*=strength*coordination[i];
        }
        if(b->correction_part<targets.size()&&b->correction_angle>0){
            const auto i=b->correction_part;
            auto parent=step_rot((*pose)[parents[i]]);
            auto inv=parent;inv.conjugate();
            math::quaternion axis(math::float4{b->correction_axis[0],b->correction_axis[1],b->correction_axis[2],0});
            auto local=inv*axis*parent;
            auto correction=math::quaternion(math::normalize_safe(
                math::float3{local.x,local.y,local.z},math::float3{1,0,0}),b->correction_angle);
            auto& m=targets[i];
            auto q=(correction*math::quaternion(math::float4{m.rotation[0],m.rotation[1],m.rotation[2],m.rotation[3]})).normalize();
            if(!q.valid())return false;
            m.rotation[0]=q.x;m.rotation[1]=q.y;m.rotation[2]=q.z;m.rotation[3]=q.w;
        }
        if(running&&!step.motor_targets(*pose,parents,targets))return false;
        if(!world.drive_ragdoll_muscles(actor,targets))return false;
        has_support|=b->grounded;
        elapsed+=dt;++ticks;
        return true;
    }
};
}
