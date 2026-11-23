// NorthStar Weather -> GPU particle frame contract. Provider-neutral;
// particle dispatch still belongs to each D3D12/Vulkan backend.
#pragma once
#include <northstarcpp/sky_environment.hpp>
#include "../vfx/gpu_particles.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace northstarcpp::render {
inline void apply_weather_particle_frame(
    particles::GpuFrame& frame, SkySnapshot const& weather,
    float delta_seconds) {
    if(!std::isfinite(delta_seconds)||delta_seconds<0.f||
       delta_seconds>.25f)
        throw std::invalid_argument("Invalid weather particle frame delta");
    auto const& w=weather.wind;
    if(!std::isfinite(w.x_mps)||!std::isfinite(w.z_mps)||
       !std::isfinite(w.speed_mps)||w.speed_mps<0.)
        throw std::invalid_argument("Non-finite weather particle wind");
    // Do not reset the provider's frame clock or its other camera/collision
    // uniforms. Frame input is exactly the wind field used by GPU clouds.
    frame.time_wind[0]=weather.settings.paused||
                       !weather.settings.enabled?0.f:delta_seconds;
    frame.time_wind[2]=static_cast<float>(std::clamp(w.x_mps,-40.,40.));
    frame.time_wind[3]=static_cast<float>(std::clamp(w.z_mps,-40.,40.));
}
} // namespace northstarcpp::render
