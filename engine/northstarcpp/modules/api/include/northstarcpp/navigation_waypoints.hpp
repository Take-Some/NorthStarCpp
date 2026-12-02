// Follow checked route segments without cutting or overshooting their corners.
#pragma once

#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace northstarcpp::navigation {

// A sweep that enters geometry near its endpoint still invalidates that
// endpoint. Only allow numerical contact at the very end of the segment.
inline bool navigation_sweep_blocked(float fraction) noexcept {
    return !std::isfinite(fraction) || fraction<1.f-.0001f;
}

// The callback receives actual foot positions, including the Pawn's current
// position rather than the previously reached raster center.
template<class SegmentBlocked>
std::size_t advance_waypoint_cursor(Vector3 position,
    std::vector<Vector3> const& path,std::size_t cursor,bool partial,
    SegmentBlocked&& blocked) {
    while(cursor<path.size()) {
        auto const& waypoint=path[cursor];
        const bool last=cursor+1==path.size();
        if((last && !partial) || std::abs(waypoint.y-position.y)>.6f ||
           std::hypot(waypoint.x-position.x,waypoint.z-position.z)>.6f)
            break;
        // Proximity alone does not prove that the next segment is reachable:
        // the Pawn can still be on the wrong side of a clearance corner.
        if(!last && blocked(position,path[cursor+1]))break;
        ++cursor;
    }
    return cursor;
}

inline float waypoint_lookahead(float remaining,float speed) noexcept {
    if(!std::isfinite(remaining) || !std::isfinite(speed) ||
       remaining<=0.f || speed<0.f)return 0.f;
    // Continuing the incoming heading beyond a corner is not part of the
    // checked path and can hit the wall that the next segment turns around.
    return std::min(remaining,std::min(1.2f,std::max(.5f,speed*.35f)));
}

} // namespace northstarcpp::navigation
