#pragma once
// NorthStarCpp original world-space cloud-shadow and volumetric fog reference.
// Shared deterministic transport model for provider implementations. This
// header alone does not schedule RenderGraph shadow/froxel GPU passes.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace northstarcpp::render {
struct WeatherPoint {
    float x=0.f,y=0.f,z=0.f;
};
struct WeatherCloudShadow {
    float coverage=.3f;
    float thickness=.55f;
    float sun_x=.2f,sun_y=.7f,sun_z=.1f;
    float cloud_base_m=2300.f;
    float wind_offset_x=0.f,wind_offset_z=0.f;
    float world_scale=1.f/850.f;
    float ambient_floor=.18f;
};
struct WeatherFogVolume {
    float density=.0f;
    float base_height=0.f;
    float height_falloff=.025f;
    float sun_forward=.15f; // Henyey-Greenstein anisotropy g
    float air_color_r=.55f,air_color_g=.66f,air_color_b=.77f;
    float direct_light=1.f;
};
struct WeatherFogIntegral {
    float transmittance=1.f;
    std::array<float,3> inscatter{};
};
inline constexpr float weather_pi=3.14159265358979323846f;
inline float weather_smooth(float x) noexcept {
    x=std::clamp(x,0.f,1.f);
    return x*x*(3.f-2.f*x);
}
inline float weather_noise(std::int32_t x,std::int32_t z) noexcept {
    auto n=std::uint32_t(x)*0x9e3779b9u^std::uint32_t(z)*0x85ebca6bu;
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
    return float(n&0x00ffffffu)/float(0x01000000u);
}
inline float weather_value_noise(float x,float z) noexcept {
    const auto ix=std::int32_t(std::floor(x));
    const auto iz=std::int32_t(std::floor(z));
    const auto fx=weather_smooth(x-float(ix));
    const auto fz=weather_smooth(z-float(iz));
    const auto a=weather_noise(ix,iz)+(weather_noise(ix+1,iz)-
        weather_noise(ix,iz))*fx;
    const auto b=weather_noise(ix,iz+1)+(weather_noise(ix+1,iz+1)-
        weather_noise(ix,iz+1))*fx;
    return a+(b-a)*fz;
}
inline float weather_cloud_shadow(
    WeatherPoint p,WeatherCloudShadow q) noexcept {
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||
       !std::isfinite(q.coverage)||!std::isfinite(q.thickness)||
       !std::isfinite(q.sun_y)||!std::isfinite(q.world_scale) ||
       !std::isfinite(q.cloud_base_m) ||
       q.sun_y<=.03f||q.coverage<=.0f||
       p.y>=q.cloud_base_m)return 1.f;
    const float solar=std::clamp(q.sun_y,.03f,1.f);
    const auto height=q.cloud_base_m-p.y;
    const auto x=(p.x+height*q.sun_x/solar+q.wind_offset_x)*
        q.world_scale;
    const auto z=(p.z+height*q.sun_z/solar+q.wind_offset_z)*
        q.world_scale;
    const float threshold=.77f-.47f*std::clamp(q.coverage,0.f,1.f);
    float shadow=0.f;
    // Small 2x2 PCF footprint in world meters, independent of screen pixels.
    for(float dx : {-0.045f,.045f})
        for(float dz : {-0.045f,.045f}) {
            const auto u=x+dx,v=z+dz;
            const float field=.64f*weather_value_noise(u,v)+
                .25f*weather_value_noise(u*2.1f,v*2.1f)+
                .11f*weather_value_noise(u*4.7f,v*4.7f);
            shadow+=weather_smooth((field-threshold)*7.5f+.5f);
        }
    shadow*=.25f*std::clamp(q.thickness,0.f,1.f);
    return std::clamp(1.f-.88f*shadow,
        std::clamp(q.ambient_floor,0.f,1.f),1.f);
}
inline WeatherFogIntegral weather_integrate_fog(
    WeatherPoint from,WeatherPoint to,WeatherFogVolume fog,
    float sun_dot_view=0.f,unsigned samples=24u) noexcept {
    WeatherFogIntegral result{};
    if(!(fog.density>0.f)||!std::isfinite(fog.density)||samples==0)
        return result;
    const auto dx=to.x-from.x,dy=to.y-from.y,dz=to.z-from.z;
    const auto distance=std::hypot(std::hypot(dx,dy),dz);
    if(!std::isfinite(distance)||distance<=.0001f)return result;
    const auto length=std::min(distance,40000.f);
    const auto steps=std::clamp(samples,4u,64u);
    const auto segment=length/float(steps);
    const auto falloff=std::clamp(fog.height_falloff,0.f,2.f);
    const auto g=std::clamp(fog.sun_forward,-.8f,.8f);
    const auto costheta=std::clamp(sun_dot_view,-1.f,1.f);
    const auto phase=(1.f-g*g)/
        (4.f*weather_pi*std::pow(
            std::max(0.05f,1.f+g*g-2.f*g*costheta),1.5f));
    for(unsigned i=0;i<steps;++i) {
        const auto t=(float(i)+.5f)*segment/distance;
        const auto h=from.y+dy*t;
        const auto density=std::clamp(fog.density,0.f,.25f)*
            std::exp(std::clamp(
                -(h-fog.base_height)*falloff,-12.f,12.f));
        const auto extinction=std::clamp(density*segment,0.f,25.f);
        const auto atten=std::exp(-extinction);
        const auto scatter=(1.f-atten)*result.transmittance;
        const auto light=.27f+std::clamp(fog.direct_light,0.f,8.f)*
            (phase*3.5f);
        for(unsigned k=0;k<3;++k) {
            const auto c=(k==0?fog.air_color_r:
                k==1?fog.air_color_g:fog.air_color_b);
            result.inscatter[k]+=scatter*std::max(0.f,c)*light;
        }
        result.transmittance*=atten;
        if(result.transmittance<.0001f)break;
    }
    result.transmittance=std::clamp(result.transmittance,0.f,1.f);
    return result;
}
} // namespace northstarcpp::render
