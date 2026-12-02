#pragma once

// Provider-private metadata in the existing light SSBO header. The public
// 48-byte light records and the forward/water consumers are unchanged.
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace northstarcpp::render::vulkan {

struct DeferredLightSelection {
    std::uint32_t sun_index_plus_one=0; // zero keeps the legacy fallback
    bool has_sky_source=false;
};

// The CSM maps already follow make_deferred_weather().sun. Only a source
// aligned to that direction may use them; unrelated directional lights stay
// in the ordinary loop. Light is the existing validated light-record type.
template<class Light>
inline DeferredLightSelection select_deferred_lights(
    const Light* lights,std::uint32_t count,const std::array<float,4>& sun) noexcept {
    DeferredLightSelection result;
    if(!lights)return result;
    double const length2=double(sun[0])*sun[0]+double(sun[1])*sun[1]+double(sun[2])*sun[2];
    bool const active=std::isfinite(sun[3])&&sun[3]>0.f&&std::isfinite(length2)&&length2>1.e-12;
    double const inverse=active?1./std::sqrt(length2):0.;
    double best=std::numeric_limits<double>::infinity();
    for(std::uint32_t i=0;i<count;++i) {
        auto const& light=lights[i];
        float const kind=light.direction_cone[3];
        if(kind==-3.f)result.has_sky_source=true;
        if(!active||kind!=-2.f)continue;
        double const x=-double(light.direction_cone[0]);
        double const y=-double(light.direction_cone[1]);
        double const z=-double(light.direction_cone[2]);
        double const source_length2=x*x+y*y+z*z;
        if(!std::isfinite(source_length2)||source_length2<=1.e-12)continue;
        double const source_inverse=1./std::sqrt(source_length2);
        double const dx=x*source_inverse-double(sun[0])*inverse;
        double const dy=y*source_inverse-double(sun[1])*inverse;
        double const dz=z*source_inverse-double(sun[2])*inverse;
        double const difference=dx*dx+dy*dy+dz*dz;
        // Tight direction match; the last equal match is the Sky source,
        // which the viewport appends after authored lights. Zero radiance
        // still owns the sun/ambient slot and must not revive a fallback.
        if(difference<=1.e-8 && difference<=best+1.e-12) {
            best=difference;result.sun_index_plus_one=i+1u;
        }
    }
    return result;
}

} // namespace northstarcpp::render::vulkan
