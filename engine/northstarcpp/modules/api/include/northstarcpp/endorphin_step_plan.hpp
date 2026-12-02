#pragma once
#include <northstarcpp/endorphin_balance.hpp>
#include <northstarcpp/endorphin_rig_profile.hpp>
namespace northstarcpp::endorphin {
// A candidate, NOT an executed foot plant. Environment validation and
// dynamic joint-space swing tracking must occur before load transfer.
struct StepPlan {
    RigProfile::SupportLimb limb;
    float target[3]{};
    float support_load_share=0,travel=0;
};
inline std::optional<StepPlan> plan_compensating_step(
    BalanceState const& balance,std::vector<NorthStarRagdollPartPose> const& pose,
    std::vector<RigProfile::SupportLimb> const& limbs) {
    if(!balance.measured_contacts||!balance.grounded||balance.stable||
       balance.margin>-.025f||balance.normal_load_n<balance.mass*9.81f*.15f||
       balance.part_load_n.size()!=pose.size()||limbs.size()<2||
       !std::isfinite(balance.capture.x)||!std::isfinite(balance.capture.z))
        return std::nullopt;
    std::optional<StepPlan> best;
    float best_score=-1.e9f;
    auto pos=[&](uint32_t i){const auto& p=pose[i].position;return math::float3{p[0],p[1],p[2]};};
    for(auto l:limbs){
        if(l.proximal>=pose.size()||l.intermediate>=pose.size()||l.terminal>=pose.size())continue;
        float share=balance.part_load_n[l.terminal]/balance.normal_load_n;
        float remaining=0;
        for(auto other:limbs)if(other.terminal!=l.terminal&&other.terminal<pose.size())
            remaining+=balance.part_load_n[other.terminal]/balance.normal_load_n;
        // Never select the sole load-bearing leg. Require meaningful support
        // on the other authored limb(s), rather than a hand or torso.
        if(share>.35f||remaining<.45f)continue;
        auto hip=pos(l.proximal),knee=pos(l.intermediate),foot=pos(l.terminal);
        if(!hip.valid()||!knee.valid()||!foot.valid())continue;
        float reach=(hip-knee).magnitude()+(knee-foot).magnitude();
        float height=hip.y-balance.center_of_pressure[1];
        if(reach<.1f||height<.1f||height>reach*1.04f)continue;
        // Stay within the measured chain reach. A crouch can extend the
        // reachable set later; never command an unreachable foot target.
        float horizontal=std::sqrt(std::max(0.f,reach*reach*.98f-height*height));
        float dx=balance.capture.x-hip.x,dz=balance.capture.z-hip.z;
        float length=std::hypot(dx,dz);
        if(length>horizontal&&length>1.e-5f){dx*=horizontal/length;dz*=horizontal/length;}
        float tx=hip.x+dx,tz=hip.z+dz;
        float sx=tx-foot.x,sz=tz-foot.z,travel=std::hypot(sx,sz);
        float cap=std::min(.65f,reach*.65f);
        if(travel>cap){tx=foot.x+sx*cap/travel;tz=foot.z+sz*cap/travel;travel=cap;}
        if(travel<.04f||std::hypot(tx-hip.x,tz-hip.z)>horizontal+.001f)continue;
        float before=std::hypot(balance.capture.x-foot.x,balance.capture.z-foot.z);
        float after=std::hypot(balance.capture.x-tx,balance.capture.z-tz);
        if(after>=before-.01f)continue;
        float score=before-after-share*.2f;
        if(score>best_score){
            best_score=score;best=StepPlan{l,{tx,balance.center_of_pressure[1],tz},remaining,travel};
        }
    }
    return best;
}
}
