// NorthStarCpp — the only Jolt <-> canonical NorthStar Math conversion boundary.
// Native Jolt types must not escape the physics provider.
#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Math/Vec3.h>
#include <Jolt/Math/Quat.h>
#include <northstarcpp/core/world_space.hpp>
#include <northstarcpp/core/spatial_math.hpp>
#include <stdexcept>

namespace northstarcpp::physics::jolt_math {
namespace j = JPH;

inline j::Vec3 to_jolt_xyz(float x,float y,float z) {
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z))
        throw std::invalid_argument("Non-finite NorthStar physics vector");
    return j::Vec3(x,y,z);
}
inline j::Vec3 to_jolt(math::float3 const& v) {
    if(!math::finite(v)) throw std::invalid_argument("Non-finite NorthStar physics vector");
    return to_jolt_xyz(v.x,v.y,v.z);
}
inline math::float3 from_jolt(j::Vec3 const& v) {
    return {v.GetX(),v.GetY(),v.GetZ()};
}
inline j::Quat to_jolt(math::quaternion const& q) {
    if(!std::isfinite(q.x)||!std::isfinite(q.y)||
       !std::isfinite(q.z)||!std::isfinite(q.w))
        throw std::invalid_argument("Non-finite NorthStar quaternion");
    return j::Quat(q.x,q.y,q.z,q.w);
}
inline math::quaternion from_jolt(j::Quat const& q) {
    math::quaternion result;
    result.x=q.GetX();result.y=q.GetY();result.z=q.GetZ();result.w=q.GetW();
    return result;
}
// Jolt owns local physics coordinates. World-position origin is supplied
// explicitly; the provider never guesses a camera or ECS origin.
inline j::RVec3 to_jolt_position(math::WorldPosition world,
                                math::WorldPosition origin={}) {
    const auto local=math::local_components_from_world(world,origin);
    if(!local)throw std::invalid_argument("Invalid or out-of-range physics position");
    return j::RVec3((*local)[0],(*local)[1],(*local)[2]);
}
inline math::WorldPosition from_jolt_position(j::RVec3 const& local,
                                              math::WorldPosition origin={}) {
    if(!math::finite(origin))throw std::invalid_argument("Invalid world origin");
    math::WorldPosition const world{
        origin.x+static_cast<double>(local.GetX()),
        origin.y+static_cast<double>(local.GetY()),
        origin.z+static_cast<double>(local.GetZ())
    };
    if(!math::finite(world))throw std::invalid_argument("Non-finite Jolt world position");
    return world;
}
} // namespace northstarcpp::physics::jolt_math
