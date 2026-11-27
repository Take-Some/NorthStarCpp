// Local crowd steering for Jolt-driven Pawns and vehicles.
#pragma once

#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace northstarcpp::navigation {
struct CrowdObstacle {
    Vector3 position{0.f,0.f,0.f};
    Vector3 velocity{0.f,0.f,0.f};
    float radius=.4f;
    bool cooperative=false;
    std::uint64_t id=0;
};
struct CrowdSteering {
    Vector3 direction{0.f,0.f,0.f};
    float velocity_scale=0.f; // [0,1] shared with native Motor speed
    bool slowed=false;
    std::size_t close_neighbors=0;
};

// A horizontal clearance probe can begin touching its supporting floor.
inline bool blocks_horizontal_steering(Vector3 normal,float x,float z) noexcept {
    return normal.y<.55f && normal.x*x+normal.z*z<-.01f;
}

namespace crowd_detail {
inline bool valid_obstacle(CrowdObstacle const& obstacle) {
    return std::isfinite(obstacle.position.x) && std::isfinite(obstacle.position.y) &&
           std::isfinite(obstacle.position.z) && std::isfinite(obstacle.velocity.x) &&
           std::isfinite(obstacle.velocity.z) && std::isfinite(obstacle.radius) &&
           obstacle.radius>=0.f;
}

inline float search_radius(float speed,float horizon,float radius,float obstacle_radius) {
    return std::max(4.f,speed*horizon+radius+obstacle_radius+2.f);
}

template<class VisitCandidates>
CrowdSteering steer(std::uint64_t own_id,Vector3 position,Vector3 desired_direction,
    float preferred_speed,float radius,float horizon_seconds,VisitCandidates visit_candidates) {
    CrowdSteering output;
    auto const finite=[](float v){return std::isfinite(v);};
    if(!finite(position.x)||!finite(position.y)||!finite(position.z)||
       !finite(desired_direction.x)||!finite(desired_direction.z)||
       !finite(preferred_speed)||preferred_speed<0.f||
       preferred_speed>100.f||!finite(radius)||radius<=0.f||
       !finite(horizon_seconds)||horizon_seconds<.1f)
        return output;
    const float desired_length=std::hypot(desired_direction.x,desired_direction.z);
    if(desired_length<.0001f || !finite(desired_length) || preferred_speed<.001f)
        return output;
    const float x=desired_direction.x/desired_length;
    const float z=desired_direction.z/desired_length;
    const float horizon=std::clamp(horizon_seconds,.2f,4.f);

    struct Nearby {
        float dx,dz,vx,vz,distance_squared,clearance_squared,comfort;
        std::uint64_t id;
    };
    std::array<Nearby,12> close;
    auto last=close.begin();
    visit_candidates(horizon,[&](CrowdObstacle const& obstacle) {
        if(obstacle.id==own_id || std::abs(obstacle.position.y-position.y)>1.8f)
            return;
        const float dx=obstacle.position.x-position.x;
        const float dz=obstacle.position.z-position.z;
        const float distance_squared=dx*dx+dz*dz;
        const float range=search_radius(preferred_speed,horizon,radius,obstacle.radius);
        if(!finite(distance_squared) || distance_squared>range*range)return;
        const float clearance=radius+obstacle.radius+.13f;
        Nearby item{dx,dz,obstacle.velocity.x,obstacle.velocity.z,distance_squared,
                    clearance*clearance,clearance+.55f,obstacle.id};
        const auto loc=std::lower_bound(close.begin(),last,item,
            [](Nearby const& a,Nearby const& b) {
                if(a.distance_squared!=b.distance_squared)
                    return a.distance_squared<b.distance_squared;
                return a.id<b.id;
            });
        if(loc==close.end())return;
        if(last!=close.end()) {
            std::move_backward(loc,last,last+1);
            ++last;
        } else {
            std::move_backward(loc,last-1,last);
        }
        *loc=item;
    });

    output.close_neighbors=static_cast<std::size_t>(last-close.begin());
    if(last==close.begin()) {
        output.direction={x,0.f,z};
        output.velocity_scale=1.f;
        return output;
    }

    static const auto rotations=[] {
        std::array<std::pair<float,float>,17> values;
        constexpr float step=3.14159265358979323846f/16.f;
        for(int turn=-8;turn<=8;++turn)
            values[turn+8]={std::cos(turn*step),std::sin(turn*step)};
        return values;
    }();
    float best_cost=std::numeric_limits<float>::infinity();
    Vector3 chosen{0.f,0.f,0.f};
    float chosen_scale=0.f;
    for(const float fraction:{1.f,.52f,0.f}) {
        const int max_turn=fraction==0.f?0:8;
        for(int turn=-max_turn;turn<=max_turn;++turn) {
            const auto [cs,sn]=rotations[turn+8];
            const float dir_x=x*cs-z*sn,dir_z=x*sn+z*cs;
            const float vx=dir_x*preferred_speed*fraction;
            const float vz=dir_z*preferred_speed*fraction;
            float cost=3.f*(1.f-fraction)*(1.f-fraction)+.016f*float(turn*turn);
            // Opposite headings take opposite world-space sides when both
            // actors prefer the same turn relative to their own heading.
            if(turn<0)cost+=.085f;
            if(cost>=best_cost)continue;
            bool dangerous=false;
            for(auto it=close.begin();it!=last;++it) {
                const float rvx=vx-it->vx,rvz=vz-it->vz;
                const float relative_speed_squared=rvx*rvx+rvz*rvz;
                const float approach=it->dx*rvx+it->dz*rvz;
                const float t=relative_speed_squared>1e-5f?
                    std::clamp(approach/relative_speed_squared,0.f,horizon):0.f;
                const float dx=it->dx-rvx*t,dz=it->dz-rvz*t;
                const float closest_squared=dx*dx+dz*dz;
                const bool overlap=it->distance_squared<it->clearance_squared;
                const bool separating=approach<0.f ||
                    (approach==0.f && relative_speed_squared>1e-5f);
                if((overlap && !separating) ||
                   (t>.0001f && closest_squared<it->clearance_squared)) {
                    dangerous=true;
                    break;
                }
                if(closest_squared<it->comfort*it->comfort) {
                    const float deficit=it->comfort-std::sqrt(closest_squared);
                    cost+=.5f*deficit*deficit;
                }
                if(cost>=best_cost)break;
            }
            if(!dangerous && cost<best_cost) {
                best_cost=cost;
                chosen={dir_x,0.f,dir_z};
                chosen_scale=fraction;
            }
        }
    }
    if(chosen_scale>0.f)output.direction=chosen;
    output.velocity_scale=chosen_scale;
    output.slowed=chosen_scale<.99f ||
        std::abs(output.direction.x-x)>.01f || std::abs(output.direction.z-z)>.01f;
    return output;
}
} // namespace crowd_detail

inline CrowdSteering steer_crowd(
    std::uint64_t own_id,Vector3 position,Vector3 desired_direction,float preferred_speed,
    float radius,std::vector<CrowdObstacle> const& neighbors,float horizon_seconds=1.7f) {
    return crowd_detail::steer(own_id,position,desired_direction,preferred_speed,
        radius,horizon_seconds,[&](float,auto visit) {
            for(auto const& obstacle:neighbors)
                if(crowd_detail::valid_obstacle(obstacle))visit(obstacle);
        });
}

class CrowdNeighborhood {
public:
    void clear() {
        obstacles_.clear();
        max_radius_=0.f;
        indexed_=false;
    }

    void add(CrowdObstacle obstacle) {
        if(!crowd_detail::valid_obstacle(obstacle))return;
        max_radius_=std::max(max_radius_,obstacle.radius);
        obstacles_.push_back(obstacle);
        indexed_=false;
    }

    // Reuse a sorted X-axis snapshot across multiple Pawn queries. A single
    // query or a small snapshot is cheaper to scan directly.
    void index() {
        if(obstacles_.size()<32 || indexed_)return;
        std::sort(obstacles_.begin(),obstacles_.end(),[](auto const& a,auto const& b) {
            return a.position.x<b.position.x;
        });
        indexed_=true;
    }

    CrowdSteering steer(std::uint64_t own_id,Vector3 position,Vector3 direction,
        float speed,float radius,float horizon_seconds=1.7f) const {
        return crowd_detail::steer(own_id,position,direction,speed,radius,horizon_seconds,
            [&](float horizon,auto visit) {
                const auto range=crowd_detail::search_radius(speed,horizon,radius,max_radius_);
                auto first=obstacles_.begin();
                auto last=obstacles_.end();
                if(indexed_) {
                    first=std::lower_bound(first,last,position.x-range,
                        [](CrowdObstacle const& obstacle,float x){return obstacle.position.x<x;});
                    last=std::upper_bound(first,last,position.x+range,
                        [](float x,CrowdObstacle const& obstacle){return x<obstacle.position.x;});
                }
                for(auto it=first;it!=last;++it)visit(*it);
            });
    }
private:
    std::vector<CrowdObstacle> obstacles_;
    float max_radius_=0.f;
    bool indexed_=false;
};

} // namespace northstarcpp::navigation
