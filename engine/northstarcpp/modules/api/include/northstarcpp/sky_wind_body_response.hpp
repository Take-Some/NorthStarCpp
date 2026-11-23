// NorthStar: original aerodynamic response for dynamic rigid bodies.
#pragma once
#include "sky_wind.hpp"
#include <algorithm>
#include <cmath>
namespace northstarcpp {
struct SkyWindBodyResponse {
    double projected_area_m2=1., drag_coefficient=1.05;
    double exposure=1., max_acceleration_mps2=12.;
};
inline bool valid_wind_body_response(SkyWindBodyResponse const& b) noexcept {
    return std::isfinite(b.projected_area_m2)&&b.projected_area_m2>=0.&&
        b.projected_area_m2<=100000.&&std::isfinite(b.drag_coefficient)&&
        b.drag_coefficient>=0.&&b.drag_coefficient<=5.&&
        std::isfinite(b.exposure)&&b.exposure>=0.&&b.exposure<=1.&&
        std::isfinite(b.max_acceleration_mps2)&&b.max_acceleration_mps2>=0.&&
        b.max_acceleration_mps2<=100.;
}
inline SkyWindVelocity wind_body_impulse(SkyWindSample const& wind,
    SkyWindVelocity velocity,double mass,double dt,
    SkyWindBodyResponse const& response) noexcept {
    if(!valid_wind_body_response(response)||!std::isfinite(mass)||mass<=0.||
       !std::isfinite(dt)||dt<=0.||dt>1.||
       !std::isfinite(velocity.x)||!std::isfinite(velocity.y)||
       !std::isfinite(velocity.z))return {};
    const double vx=wind.x_mps-velocity.x,vy=wind.y_mps-velocity.y,
                 vz=wind.z_mps-velocity.z;
    const double speed=std::hypot(std::hypot(vx,vy),vz);
    if(!std::isfinite(speed)||speed<1.e-5)return {};
    const double factor=0.5*1.225*speed*response.drag_coefficient*
                        response.exposure*response.projected_area_m2*dt;
    double x=vx*factor,y=vy*factor,z=vz*factor;
    const double magnitude=std::hypot(std::hypot(x,y),z);
    const double limit=std::min(mass*response.max_acceleration_mps2*dt,95.);
    if(magnitude>limit&&magnitude>0.) {
        const double k=limit/magnitude;x*=k;y*=k;z*=k;
    }
    return {x,y,z};
}
} // namespace northstarcpp
