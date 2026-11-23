#pragma once
// NorthStar physically delayed thunder: world coordinates in metres.
#include <cmath>
namespace northstarcpp {
struct ThunderPoint {double x=0.,y=0.,z=0.;};
struct ThunderPropagation {double distance_m=0.,speed_mps=0.,delay_seconds=0.;bool valid=false;};
inline ThunderPropagation thunder_propagation(ThunderPoint source,
    ThunderPoint listener,double temperature_c=20.,ThunderPoint wind={}) noexcept {
    auto finite=[](double x){return std::isfinite(x);};
    if(!finite(source.x)||!finite(source.y)||!finite(source.z)||
       !finite(listener.x)||!finite(listener.y)||!finite(listener.z)||
       !finite(temperature_c)||temperature_c < -60.||temperature_c>60.||
       !finite(wind.x)||!finite(wind.y)||!finite(wind.z))return {};
    const double dx=listener.x-source.x,dy=listener.y-source.y,
                 dz=listener.z-source.z;
    const double distance=std::hypot(std::hypot(dx,dy),dz);
    if(!finite(distance)||distance>100000.)return {};
    // Dry-air speed; c(20 C) ~343.2 m/s. Wind component is path-averaged.
    const double speed=331.3*std::sqrt((273.15+temperature_c)/273.15);
    const double wind_along=distance>1.e-9?
        (wind.x*dx+wind.y*dy+wind.z*dz)/distance:0.;
    const double effective=speed+wind_along;
    if(!finite(effective)||effective<200.||effective>500.)return {};
    return {distance,effective,distance/effective,true};
}
}
