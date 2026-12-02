// NorthStar: deterministic, provider-neutral wind for weather, vegetation and VFX.
// This is an independent implementation. Cloud UV velocity is converted to
// world-space m/s at one boundary; consumers must not invent their own clocks.
#pragma once
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include "sky_wind_disturbances.hpp"
#include "sky_atmosphere.hpp"

namespace northstarcpp {
struct SkyWindSample {
    double x_mps=0.0;
    double z_mps=0.0;
    double speed_mps=0.0;
    double gust_multiplier=1.0;
    // Vertical component from downwash, vortexes or thermal updrafts.
    double y_mps=0.0;
};

class SkyWindField final {
public:
    // heading=0 is +Z (north), 90 is +X. Gust is [0,1].
    // world_x/z are metres; a smooth spatial phase makes gusts coherent across
    // neighboring objects without forcing the entire scene to sway in lockstep.
    static SkyWindSample sample(double seconds,double cloud_uv_speed,
                                double heading_degrees,double gustiness,
                                double world_x=0.,double world_z=0.) noexcept {
        if(!std::isfinite(seconds)||!std::isfinite(cloud_uv_speed)||
           !std::isfinite(heading_degrees)||!std::isfinite(gustiness)||
           !std::isfinite(world_x)||!std::isfinite(world_z))return {};
        constexpr double pi=3.14159265358979323846;
        const double speed=std::clamp(cloud_uv_speed*220.,0.,40.);
        const double strength=std::clamp(gustiness,0.,1.);
        const double spatial=world_x*.0019+world_z*.0011;
        // Incommensurate low-frequency components avoid a visible short loop.
        const double slow=std::sin(seconds*.31+spatial);
        const double fast=std::sin(seconds*.83-spatial*1.73+1.4);
        const double gust=.65*slow+.35*fast;
        const double multiplier=std::clamp(1.+strength*.85*gust,.15,1.85);
        // Wind veers slowly during gusts. Rotation is bounded, and the vector
        // retains its speed so downstream effects can use the same magnitude.
        const double angle=heading_degrees*pi/180.+
            strength*.13*std::sin(seconds*.17+spatial*.7);
        const double magnitude=speed*multiplier;
        return {magnitude*std::sin(angle),
                magnitude*std::cos(angle),magnitude,multiplier};
    }
};
// Immutable velocity field for one simulation frame, shared with rendering.
struct SkyWindFrame {
    double seconds=0., cloud_speed=0., heading_degrees=0., gustiness=0.;
    // Snapshot shares immutable source records without per-entity allocations.
    std::shared_ptr<std::vector<SkyWindSource> const> sources;
    SkyAtmosphereFrame atmosphere;
    SkyWindSample at(double world_x,double world_y,double world_z) const noexcept {
        auto const local=atmosphere.at(world_x,world_y,world_z);
        const double speed=cloud_speed+(local.weather.values.wind_speed-cloud_speed)*local.influence;
        auto result=SkyWindField::sample(seconds,speed,
            heading_degrees,gustiness,world_x,world_z);
        result.x_mps+=local.x_mps;result.y_mps+=local.y_mps;result.z_mps+=local.z_mps;
        if(sources)for(auto const& s:*sources) {
            const auto v=sample_wind_source(s,seconds,world_x,world_y,world_z);
            result.x_mps+=v.x;
            result.y_mps+=v.y;
            result.z_mps+=v.z;
        }
        // Only the physical velocity is capped; no artificial animation phase.
        const double magnitude=std::hypot(std::hypot(result.x_mps,result.y_mps),
                                          result.z_mps);
        if(magnitude>120.) {
            const double k=120./magnitude;
            result.x_mps*=k;
            result.y_mps*=k;
            result.z_mps*=k;
        }
        result.speed_mps=std::hypot(std::hypot(result.x_mps,result.y_mps),
                                    result.z_mps);
        return result;
    }
    SkyWindSample at(double world_x,double world_z) const noexcept {
        return at(world_x,0.,world_z);
    }
};
} // namespace northstarcpp
