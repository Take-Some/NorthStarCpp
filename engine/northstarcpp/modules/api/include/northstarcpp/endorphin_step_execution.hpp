#pragma once
#include <northstarcpp/endorphin_step_plan.hpp>
namespace northstarcpp::endorphin {
enum class StepPhase {Idle,WeightShift,Swing,Stabilize,Complete,Aborted};
inline math::float3 step_pos(NorthStarRagdollPartPose const& p){
    return {p.position[0],p.position[1],p.position[2]};
}
inline math::quaternion step_rot(NorthStarRagdollPartPose const& p){
    return math::quaternion(math::float4{p.rotation[0],p.rotation[1],p.rotation[2],p.rotation[3]}).normalize();
}
inline math::quaternion align_step(math::float3 a,math::float3 b){
    a=math::normalize_safe(a,{0,1,0});b=math::normalize_safe(b,{0,1,0});
    float d=std::clamp(a.dot_product(b),-1.f,1.f);
    if(d<-.9999f){
        auto ref=std::abs(a.x)<.8f?math::float3{1,0,0}:math::float3{0,0,1};
        return math::quaternion(math::normalize_safe(math::cross_product(a,ref),{0,1,0}),3.14159265f);
    }
    auto c=math::cross_product(a,b);
    return math::quaternion(math::float4{c.x,c.y,c.z,1.f+d}).normalize();
}
struct StepExecution {
    StepPhase phase=StepPhase::Idle;
    StepPlan plan{};
    NorthStarRagdollStepSite site{};
    math::float3 start{0,0,0},goal{0,0,0};
    math::quaternion foot_rotation=math::quaternion(math::float4{0,0,0,1});
    float time=0,phase_time=0,swing_duration=.36f,peak_lift=0,landing_impulse=0;
    float initial_margin=0,stable_time=0,contact_time=0;
    bool released=false;
    math::float3 stance_shift{0,0,0},body_shift{0,0,0};
    math::float3 entry_com{0,0,0};
    std::vector<NorthStarRagdollPartPose> initial_pose;
    std::vector<RigProfile::SupportLimb> stance_limbs;
    bool running()const{return phase==StepPhase::WeightShift||phase==StepPhase::Swing||phase==StepPhase::Stabilize;}
    void abort(){if(running())phase=StepPhase::Aborted;}
    bool begin(StepPlan const& p,NorthStarRagdollStepSite const& s,
        std::vector<NorthStarRagdollPartPose> const& pose,BalanceState const& b,
        std::vector<RigProfile::SupportLimb> const& limbs={}){
        if(phase!=StepPhase::Idle||p.limb.terminal>=pose.size()||!b.measured_contacts||
           !b.grounded||s.clearance<=0||!std::isfinite(s.clearance))return false;
        start=step_pos(pose[p.limb.terminal]);
        goal={s.origin[0],s.origin[1],s.origin[2]};
        if(!start.valid()||!goal.valid()||(goal-start).magnitude()>.8f)return false;
        plan=p;site=s;foot_rotation=step_rot(pose[p.limb.terminal]);
        initial_margin=b.margin;initial_pose=pose;stance_limbs.clear();
        for(auto l:limbs)if(l.terminal!=p.limb.terminal&&l.terminal<pose.size()&&
            l.terminal<b.part_load_n.size()&&b.part_load_n[l.terminal]>b.mass*9.81f*.10f)
            stance_limbs.push_back(l);
        if(stance_limbs.empty())return false;
        entry_com={b.com[0],b.com[1],b.com[2]};
        math::float3 support{0,0,0};float total=0;
        for(auto l:stance_limbs){
            float w=b.part_load_n[l.terminal];
            support+=step_pos(pose[l.terminal])*w;total+=w;
        }
        if(total<=0)return false;
        support=support*(1.f/total);
        stance_shift={support.x-entry_com.x,0,support.z-entry_com.z};
        const float len=stance_shift.magnitude();
        if(len>.12f)stance_shift=stance_shift*(.12f/len);
        swing_duration=std::clamp(.24f+p.travel*.65f,.28f,.55f);
        phase=StepPhase::WeightShift;return true;
    }
    void update(float dt,BalanceState const& b,
        std::vector<NorthStarRagdollPartPose> const& pose,
        std::vector<NorthStarRagdollContact> const& contacts,
        std::vector<RigProfile::SupportLimb> const& limbs){
        if(!running()||dt<=0||!std::isfinite(dt))return;
        dt=std::min(dt,.05f);time+=dt;phase_time+=dt;
        auto index=plan.limb.terminal;
        if(index>=pose.size()||index>=b.part_load_n.size()||!b.measured_contacts){abort();return;}
        const auto foot=step_pos(pose[index]);
        if(!foot.valid()){abort();return;}
        float retained=0;
        for(auto l:limbs)if(l.terminal!=index&&l.terminal<b.part_load_n.size())retained+=b.part_load_n[l.terminal];
        const float weight=b.mass*9.81f;
        if(time>1.2f||weight<=0||!std::isfinite(weight)){abort();return;}
        if(phase!=StepPhase::Stabilize && retained<weight*.12f){
            contact_time+=dt;if(contact_time>.075f){abort();return;}
        }else contact_time=0;
        const float load=b.part_load_n[index];
        // Closed-loop COM shift, with a bounded position command. This
        // changes only IK targets; the support reactions move the body.
        const float blend=std::clamp(time/.15f,0.f,1.f);
        auto desired=entry_com+stance_shift*blend;
        math::float3 error{desired.x-b.com[0],0,desired.z-b.com[2]};
        math::float3 correction=error*.65f-math::float3{b.velocity[0],0,b.velocity[2]}*.07f;
        auto shift=(desired-entry_com)+correction;
        if(phase==StepPhase::Stabilize){
            // Use loaded contact points, not entry COM, to choose the
            // equilibrium. In a two-point footprint this is a line segment.
            math::float3 stance{0,0,0},swing{0,0,0};float sw=0,fw=0;
            for(auto const& c:contacts){
                if(c.normal[1]<.58f||c.normal_impulse_ns<=0)continue;
                const float w=c.normal_impulse_ns*c.normal[1];
                math::float3 pos{c.point[0],0,c.point[2]};
                if(c.part==index){swing+=pos*w;fw+=w;}
                else for(auto l:stance_limbs)if(c.part==l.terminal){stance+=pos*w;sw+=w;break;}
            }
            if(sw>1.e-6f&&fw>1.e-6f){
                stance=stance*(1.f/sw);swing=swing*(1.f/fw);
                auto line=swing-stance;
                math::float3 capture{b.capture.x,0,b.capture.z};
                const float den=line.dot_product(line);
                float fraction=den>1.e-6f?std::clamp((capture-stance).dot_product(line)/den,.12f,.88f):.5f;
                auto equilibrium=stance+line*fraction;
                auto capture_error=equilibrium-capture;
                // Integrate the correction in target space; no added root force.
                shift=body_shift+capture_error*std::clamp(dt*65.f,0.f,.65f);
            }
        }
        float length=shift.magnitude();
        if(length>.16f)shift=shift*(.16f/length);
        body_shift+=(shift-body_shift)*std::clamp(dt*14.f,0.f,1.f);
        if(phase==StepPhase::WeightShift){
            if(retained>weight*.20f&&load<weight*.30f&&phase_time>=.025f){
                phase=StepPhase::Swing;phase_time=0;
                start=foot;
            }else if(phase_time>.22f)abort();
            return;
        }
        if(phase==StepPhase::Swing){
            peak_lift=std::max(peak_lift,foot.y-start.y);
            if(load<weight*.025f&&peak_lift>.025f)released=true;
            if(released&&phase_time>=swing_duration*.65f&&
               std::hypot(foot.x-goal.x,foot.z-goal.z)<.075f&&std::abs(foot.y-goal.y)<.085f){
                for(auto const& c:contacts)
                    if(c.part==index&&c.support_body==site.support_body&&c.normal[1]>.58f&&
                       c.normal_impulse_ns>.002f&&load>weight*.035f){
                        landing_impulse=c.normal_impulse_ns;phase=StepPhase::Stabilize;phase_time=0;break;
                    }
            }
            if(phase==StepPhase::Swing&&phase_time>swing_duration+.25f)abort();
        }else if(phase==StepPhase::Stabilize){
            if(b.grounded&&b.stable&&load>weight*.035f&&retained>weight*.10f)
                stable_time+=dt;
            else stable_time=0;
            if(stable_time>=.10f)phase=StepPhase::Complete;
            else if(phase_time>.35f)abort();
        }
    }
    math::float3 target()const{
        if(phase==StepPhase::WeightShift)return start;
        if(phase!=StepPhase::Swing)return goal;
        float t=std::clamp(phase_time/swing_duration,0.f,1.f);
        float u=t*t*(3-2*t);
        auto p=start+(goal-start)*u;
        p.y+=site.clearance*std::sin(3.14159265f*t);
        return p;
    }
    // Analytic two-link IK operates on observed body positions. Outputs
    // parent-relative quaternion targets only; no write to body transforms.
    bool motor_targets(std::vector<NorthStarRagdollPartPose> const& pose,
        std::vector<uint32_t> const& parents,std::vector<NorthStarRagdollMotorTarget>& targets)const{
        if(!running())return true;
        if(initial_pose.size()!=pose.size())return false;
        auto solve=[&](RigProfile::SupportLimb l,math::float3 hip,math::float3 foot,
            math::quaternion parent_rotation,math::quaternion terminal_rotation){
        if(l.proximal>=pose.size()||l.intermediate>=pose.size()||l.terminal>=pose.size()||
           parents.size()!=pose.size()||targets.size()!=pose.size()||
           parents[l.proximal]>=l.proximal||parents[l.intermediate]!=l.proximal||
           parents[l.terminal]!=l.intermediate)return false;
        auto h=step_pos(pose[l.proximal]),k=step_pos(pose[l.intermediate]),f=step_pos(pose[l.terminal]);
        auto a=k-h,b=f-k;float len1=a.magnitude(),len2=b.magnitude();
        if(len1<.03f||len2<.03f)return false;
        auto v=foot-hip;float d=v.magnitude();
        if(!std::isfinite(d)||d<.001f)return false;
        auto dir=v*(1.f/d);
        d=std::clamp(d,std::abs(len1-len2)+.001f,len1+len2-.001f);
        float along=(len1*len1-len2*len2+d*d)/(2*d);
        float height=std::sqrt(std::max(0.f,len1*len1-along*along));
        auto seed=step_pos(initial_pose[l.intermediate])-step_pos(initial_pose[l.proximal]);
        if(l.knee_pole_local.magnitude()>.5f){
            // Parent rotation is a native active quaternion.
            auto q=parent_rotation;q.conjugate();
            seed=math::create_rotation(q).transform_direction(l.knee_pole_local);
        }
        auto bend=seed-dir*seed.dot_product(dir);
        if(bend.magnitude()<.001f){
            auto ref=std::abs(dir.z)<.9f?math::float3{0,0,1}:math::float3{1,0,0};
            bend=ref-dir*ref.dot_product(dir);
        }
        bend=math::normalize_safe(bend,{0,0,1});
        auto desired_k=hip+dir*along+bend*height;
        auto desired_f=hip+dir*d;
        // Reference the entry orientations, rather than accumulating twist
        // from the moving body on each feedback update.
        auto ref_a=step_pos(initial_pose[l.intermediate])-step_pos(initial_pose[l.proximal]);
        auto ref_b=step_pos(initial_pose[l.terminal])-step_pos(initial_pose[l.intermediate]);
        auto q1=(align_step(ref_a,desired_k-hip)*step_rot(initial_pose[l.proximal])).normalize();
        auto q2=(align_step(ref_b,desired_f-desired_k)*step_rot(initial_pose[l.intermediate])).normalize();
        auto set=[&](uint32_t i,math::quaternion parent,math::quaternion child){
            parent.conjugate();auto q=(parent*child).normalize();
            targets[i]={{q.x,q.y,q.z,q.w},1.f};
            return q.valid();
        };
        return set(l.proximal,parent_rotation,q1)&&
               set(l.intermediate,q1,q2)&&set(l.terminal,q2,terminal_rotation);
        };
        for(auto l:stance_limbs){
            if(l.proximal>=pose.size()||l.terminal>=pose.size()||parents[l.proximal]>=l.proximal)return false;
            if(!solve(l,step_pos(initial_pose[l.proximal])+body_shift,step_pos(initial_pose[l.terminal]),
                step_rot(initial_pose[parents[l.proximal]]),step_rot(initial_pose[l.terminal])))return false;
        }
        auto l=plan.limb;
        if(l.proximal>=pose.size()||parents[l.proximal]>=l.proximal)return false;
        return solve(l,step_pos(initial_pose[l.proximal])+body_shift,target(),
            step_rot(initial_pose[parents[l.proximal]]),foot_rotation);
    }
};
}
