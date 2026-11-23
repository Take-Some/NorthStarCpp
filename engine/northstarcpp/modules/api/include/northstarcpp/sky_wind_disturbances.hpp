// NorthStar: original spatial wind sources, shared by geometry, VFX and physics.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace northstarcpp {
enum class SkyWindSourceKind : std::uint8_t {
    gust_front, radial_blast, vortex, downwash, thermal
};
struct SkyWindSource {
    SkyWindSourceKind kind=SkyWindSourceKind::gust_front;
    double x=0., y=0., z=0.;
    double radius_m=10., speed_mps=10.;
    double direction_x=1., direction_z=0.;
    double start_seconds=0., duration_seconds=0.; // 0 duration: sustained
};
struct SkyWindVelocity {double x=0.,y=0.,z=0.;};
inline bool valid_wind_source(SkyWindSource const& s) noexcept {
    auto finite=[](double v){return std::isfinite(v);};
    return static_cast<unsigned>(s.kind)<=static_cast<unsigned>(SkyWindSourceKind::thermal) &&
        finite(s.x)&&finite(s.y)&&finite(s.z)&&
        finite(s.radius_m)&&s.radius_m>.01&&s.radius_m<=100000. &&
        finite(s.speed_mps)&&s.speed_mps>=0.&&s.speed_mps<=200. &&
        finite(s.direction_x)&&finite(s.direction_z)&&
        finite(s.start_seconds)&&finite(s.duration_seconds)&&
        s.duration_seconds>=0.&&s.duration_seconds<=86400.;
}
inline SkyWindVelocity sample_wind_source(SkyWindSource const& s,
    double time,double x,double y,double z) noexcept {
    if(!valid_wind_source(s)||!std::isfinite(time)||!std::isfinite(x)||
       !std::isfinite(y)||!std::isfinite(z)||time<s.start_seconds)return {};
    const double age=time-s.start_seconds;
    if(s.duration_seconds>0.&&age>=s.duration_seconds)return {};
    const double dx=x-s.x,dy=y-s.y,dz=z-s.z;
    const double r2=s.radius_m*s.radius_m,dist2=dx*dx+dy*dy+dz*dz;
    if(dist2>=r2)return {};
    const double u=std::clamp(1.-std::sqrt(dist2)/s.radius_m,0.,1.);
    double envelope=u*u*(3.-2.*u);
    if(s.duration_seconds>0.)
        envelope*=std::clamp(std::min(age,s.duration_seconds-age)*4.,0.,1.);
    const double speed=s.speed_mps*envelope;
    const double h=std::hypot(dx,dz),a=std::hypot(s.direction_x,s.direction_z);
    const double ax=a>1.e-9?s.direction_x/a:1.;
    const double az=a>1.e-9?s.direction_z/a:0.;
    const double rx=h>1.e-9?dx/h:ax,rz=h>1.e-9?dz/h:az;
    switch(s.kind) {
    case SkyWindSourceKind::gust_front:return {speed*ax,0.,speed*az};
    case SkyWindSourceKind::radial_blast:return {speed*rx,0.,speed*rz};
    case SkyWindSourceKind::vortex:return {-speed*rz,speed*.12,speed*rx};
    case SkyWindSourceKind::downwash:return {speed*rx*.65,-speed,speed*rz*.65};
    case SkyWindSourceKind::thermal:return {0.,speed,0.};
    }
    return {};
}
} // namespace northstarcpp
