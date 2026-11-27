#pragma once
// Pure vehicle traffic controller: no renderer/physics dependency; SI units.
#include "vehicle_rig_xml.hpp"
#include "../vehicle/shared/kinematics.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
namespace northstarcpp::vehicle_traffic {
struct Observation {
    float x=0,z=0,heading=0,speed=0,target_x=0,target_z=0,route_speed=0,radius=2;
    std::optional<float> obstacle_distance;
};
struct Command {
    float throttle=0,steering=0,brake=1,target_speed=0;
    bool arrived=false,obstacle_hold=false;
};
inline Command plan(Observation const& o,
                    VehicleTrafficProfile const& p=VehicleTrafficProfile{}) noexcept {
    Command r{};
    auto finite=[](float x){return std::isfinite(x);};
    if(!finite(o.x)||!finite(o.z)||!finite(o.heading)||!finite(o.speed)||
       !finite(o.target_x)||!finite(o.target_z)||!finite(o.route_speed)||
       !finite(o.radius)||o.radius<0||o.route_speed<0||
       !finite(p.cruise_speed_mps)||p.cruise_speed_mps<0||
       !finite(p.minimum_gap_m)||p.minimum_gap_m<0||
       !finite(p.headway_seconds)||p.headway_seconds<0||
       !finite(p.comfortable_brake_mps2)||p.comfortable_brake_mps2<=0)return r;
    float const dx=o.target_x-o.x,dz=o.target_z-o.z;
    float const distance=std::hypot(dx,dz);
    if(!finite(distance))return r;
    float const speed=std::max(0.f,o.speed);
    if(distance<=o.radius && std::abs(o.speed)<.3f){r.arrived=true;return r;}
    float const error=std::remainder(std::atan2(dx,dz)-o.heading,6.283185307179586f);
    float const braking=std::clamp(p.comfortable_brake_mps2,.5f,15.f);
    r.steering=std::clamp(error/.75f,-1.f,1.f);
    float target=std::min(o.route_speed,p.cruise_speed_mps);
    target=std::min(target,vehicle::kinematics::speed_for_stopping_distance(braking,distance-o.radius));
    target=std::min(target,std::max(1.5f,o.route_speed/(1.f+2.f*std::abs(error))));
    if(distance<=o.radius)target=0.f;
    if(o.obstacle_distance) {
        if(!finite(*o.obstacle_distance)||*o.obstacle_distance<0.f)return Command{};
        float const headway=std::clamp(p.headway_seconds,0.f,10.f);
        float const gap=p.minimum_gap_m+speed*headway;
        float const free=std::max(0.f,*o.obstacle_distance-gap);
        target=std::min(target,vehicle::kinematics::speed_for_stopping_distance(braking,free));
        // Solve v*headway + v*v/(2*braking) <= available distance.
        // This also bounds acceleration when the vehicle starts from rest.
        double const available=std::max(0.f,*o.obstacle_distance-p.minimum_gap_m);
        double const reaction=braking*headway;
        if(available>0.) {
            double const twice_ad=2.*braking*available;
            target=std::min(target,float(twice_ad/(std::sqrt(reaction*reaction+twice_ad)+reaction)));
        }
        r.obstacle_hold=free<=.01f;
    }
    r.target_speed=target;
    r.throttle=std::clamp((target-o.speed)*.45f,0.f,1.f);
    r.brake=std::clamp((o.speed-target)*.35f,0.f,1.f);
    if(target<.1f) {r.throttle=0.f;r.brake=std::max(r.brake,.8f);}
    return r;
}
} // namespace northstarcpp::vehicle_traffic
