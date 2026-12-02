// Navigation clearances derived from the same authored collider as Jolt.
// Sphere probes are a bounded approximation, not a full capsule/box sweep.
#pragma once

#include <northstarcpp/collision_authoring.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace northstarcpp::navigation {

struct NavigationAgent {
    static constexpr float floor_skin=.02f;
    static constexpr float minimum_lower_probe=.55f;
    static constexpr std::size_t max_probes=3;

    // Probe radius excludes collider translation. Crowd radius encloses the
    // horizontal collider around the Pawn origin, including that translation.
    float radius=0.f;
    float crowd_radius=0.f;
    float height=0.f;
    std::array<Vector3,max_probes> probe_offsets{};
    std::size_t probe_count=0;
    bool supported=false;
    bool conservative_box=false;
};

inline NavigationAgent navigation_agent(collision_authoring::Collider const& collider) {
    NavigationAgent agent;
    if(!collision_authoring::valid(collider))return agent;
    using Shape=collision_authoring::Shape;
    switch(collider.shape) {
    case Shape::Sphere:
        // Jolt uses width for a sphere's diameter; the other dimensions do
        // not change its shape or its height above the authored foot origin.
        agent.radius=collider.dimensions.x*.5f;
        agent.height=collider.dimensions.x;
        break;
    case Shape::Capsule:
        agent.radius=collider.dimensions.x*.5f;
        agent.height=collider.dimensions.y;
        break;
    case Shape::Box:
        // A circular horizontal envelope includes every box corner for any
        // yaw. Raising the probe prevents its larger radius intersecting the
        // supporting floor, but can conservatively reject low ceilings.
        agent.radius=std::hypot(collider.dimensions.x,collider.dimensions.z)*.5f;
        agent.height=collider.dimensions.y;
        agent.conservative_box=true;
        break;
    default:
        // Authored dimensions do not prove the bounds of cooked meshes or
        // convex hulls. The caller must stop or use a native shape query.
        return agent;
    }
    agent.crowd_radius=agent.radius+std::hypot(collider.offset.x,collider.offset.z);
    // Keep the planner's established lower-body step clearance. A capsule
    // probe at radius+skin can start inside a valid sloping floor raster.
    const float lower=collider.shape==Shape::Sphere?
        agent.radius+NavigationAgent::floor_skin:
        std::max(agent.radius+NavigationAgent::floor_skin,
                 NavigationAgent::minimum_lower_probe);
    const float upper=std::max(lower,agent.height-agent.radius+NavigationAgent::floor_skin);
    const std::array<float,3> levels{lower,(lower+upper)*.5f,upper};
    for(float level:levels) {
        const Vector3 offset{collider.offset.x,collider.offset.y+level,collider.offset.z};
        if(agent.probe_count &&
           std::abs(offset.y-agent.probe_offsets[agent.probe_count-1].y)<.0001f)
            continue;
        agent.probe_offsets[agent.probe_count++]=offset;
    }
    agent.supported=true;
    return agent;
}

inline NavigationAgent navigation_agent(Scene const& scene,SceneObject const& object) {
    return navigation_agent(collision_authoring::for_object(scene,object));
}

} // namespace northstarcpp::navigation
