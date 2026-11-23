#pragma once
// NorthStar Endorphin: preserve biological gait phase across direct YCD
// locomotion switches. Work is performed ONCE per clip change, never every
// render frame. Only genuine keyed leg joints participate in matching.
#include <northstarcpp/skeleton.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace northstarcpp::viewport_detail {
inline bool repeating_gait_clip(std::string_view ref) noexcept {
    return ref.find("walk-loop")!=ref.npos ||
           ref.find("run-loop")!=ref.npos ||
           ref.find("sprint-loop")!=ref.npos;
}

inline float matched_locomotion_start(
    Skeleton const& skeleton,SkeletalClip const& target,
    std::vector<JointTransform> const& outgoing,
    float old_normalized_phase) noexcept {
    if(!target.loop ||target.frames<3 ||target.sample_rate<1.f ||
       outgoing.size()!=skeleton.joints.size() ||
       target.joints.empty() ||
       target.samples.size()!=std::size_t(target.frames)*target.joints.size())
        return 0.f;
    struct Match {
        std::size_t bone,track;
        float weight;
    };
    constexpr std::array<std::pair<std::string_view,float>,7> roles{{
        {"l_upper_leg",.8f},{"r_upper_leg",.8f},
        {"l_knee",1.3f},{"r_knee",1.3f},
        {"l_ankle",1.6f},{"r_ankle",1.6f},
        {"pelvis",.4f}
    }};
    std::array<Match,7> matches{};
    unsigned used=0;
    for(auto const& [name,weight]:roles) {
        auto const bone=skeleton.joint_index(name);
        if(bone>=outgoing.size())continue;
        auto it=std::find(target.joints.begin(),target.joints.end(),bone);
        if(it==target.joints.end())continue;
        matches[used++]={bone,std::size_t(it-target.joints.begin()),weight};
    }
    if(used<4)return 0.f; // A sparse action clip is NOT a gait source.
    const unsigned count=target.frames-1;
    const float prior=std::isfinite(old_normalized_phase)?
        old_normalized_phase-std::floor(old_normalized_phase):0.f;
    float best_cost=std::numeric_limits<float>::infinity();
    unsigned best_frame=0;
    for(unsigned frame=0;frame<count;++frame) {
        float cost=0.f;
        for(unsigned m=0;m<used;++m) {
            auto const& entry=matches[m];
            auto const& from=outgoing[entry.bone];
            auto const& to=target.samples[
                std::size_t(frame)*target.joints.size()+entry.track];
            const auto offset=from.position-to.position;
            const float translation=offset.x*offset.x+
                                    offset.y*offset.y+
                                    offset.z*offset.z;
            const float qdot=std::clamp(std::abs(
                from.rotation.x*to.rotation.x+
                from.rotation.y*to.rotation.y+
                from.rotation.z*to.rotation.z+
                from.rotation.w*to.rotation.w),0.f,1.f);
            cost+=entry.weight*(.45f*translation+1.f-qdot*qdot);
        }
        // Same-side prior removes ambiguity at symmetric foot strikes.
        // It is deliberately weak: actual hip/knee/ankle pose wins.
        const float t=float(frame)/float(count);
        const float distance=std::abs(t-prior);
        const float wrap=std::min(distance,1.f-distance);
        cost+=.10f*wrap*wrap;
        if(cost<best_cost) {
            best_cost=cost;
            best_frame=frame;
        }
    }
    return float(best_frame)/target.sample_rate;
}
} // namespace northstarcpp::viewport_detail
