// Horizontal formation slots for walking Pawns. Yaw is in radians, +Z forward.
#pragma once
#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace northstarcpp::navigation {
enum class Formation { Column, Pairs, Wedge };
inline constexpr std::size_t max_formation_followers=8;

struct FormationSlot {
    std::uint64_t leader;
    std::size_t leader_index;
    Formation shape;
    std::size_t index;
    float spacing;

    Vector3 destination(Vector3 origin,float yaw) const noexcept {
        float back=float(index+1)*spacing,side=0.f;
        if(shape!=Formation::Column) {
            const float row=float(index/2+1);
            back=row*spacing;
            side=(index%2==0?-1.f:1.f)*spacing*
                 (shape==Formation::Wedge?row:.5f);
        }
        const float s=std::sin(yaw),c=std::cos(yaw);
        return {origin.x+side*c-back*s,origin.y,origin.z-side*s-back*c};
    }
};

// Distinct arrival and restart distances keep a settled follower still when
// the leader shifts weight. An active raster gets to finish even at low budgets.
inline bool refresh_formation_goal(Vector3 slot,Vector3 position,Vector3 goal,
                                   bool pursuing,bool building,float travel_seconds) noexcept {
    const Vector3 from=pursuing?goal:position;
    const float dx=slot.x-from.x,dz=slot.z-from.z;
    if(pursuing && (building || travel_seconds<.65f))return false;
    const float radius=pursuing?.85f:.65f;
    return dx*dx+dz*dz>radius*radius || std::abs(slot.y-from.y)>.6f;
}

inline float formation_speed(float walk,float run,float distance,float spacing) noexcept {
    const float catch_up=std::clamp((distance-2.f*spacing)/(2.f*spacing),0.f,1.f);
    return walk+(std::max(walk,run)-walk)*catch_up;
}

inline float arrival_speed(float cruise,float distance,float seconds) noexcept {
    if(distance<=0.f || seconds<=0.f)return 0.f;
    return std::min({cruise, std::max(.35f,2.5f*distance), distance/seconds});
}
} // namespace northstarcpp::navigation
