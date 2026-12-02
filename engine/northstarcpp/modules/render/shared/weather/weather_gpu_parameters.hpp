#pragma once

#include <northstarcpp/render_sky_api.h>
#include <northstarcpp/render_sky_layers_api.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace northstarcpp::render {

using CloudShadowLayers = std::array<std::array<float,4>,NORTHSTARCPP_RENDER_CLOUD_LAYERS>;

struct alignas(16) DeferredWeatherUniforms {
    std::array<float,4> sun{};
    CloudShadowLayers cloud_layers{}; // altitude (m), optical depth, X/Z advection (km)
};
static_assert(sizeof(CloudShadowLayers)==48);
static_assert(sizeof(DeferredWeatherUniforms)==64);

inline DeferredWeatherUniforms make_deferred_weather(
    NorthStarGpuSkyUniforms const& sky,NorthStarGpuCloudLayers const& layers,
    bool cloud_shadows) noexcept {
    const float fallback_length=std::hypot(.45f,.82f,.35f);
    DeferredWeatherUniforms result{};
    result.sun={.45f/fallback_length,.82f/fallback_length,.35f/fallback_length,1.f};
    if(sky.flags[0]<=.5f)return result;

    auto const& direction=sky.sun_direction;
    const float length=std::hypot(direction[0],direction[1],direction[2]);
    result.sun[3]=0.f;
    if(length<=.0001f || direction[1]<=.005f)return result;
    result.sun={direction[0]/length,direction[1]/length,direction[2]/length,
        sky.flags[1]>.5f?std::clamp(sky.atmosphere[0]*sky.atmosphere[2],0.f,4.f):0.f};
    if(!cloud_shadows || sky.flags[3]<=.5f || result.sun[3]<=0.f ||
       sky.cloud[0]<=0.f)return result;

    // Match the procedural sky's downstream/rightward wind frame. The GPU
    // integrates a coarse optical column rather than marching the visible volume.
    constexpr float defaults[3][4]{
        {1.70f,4.90f,1.f,1.f},
        {7.10f,8.35f,1.f,1.f},
        {3.45f,4.90f,1.f,1.f}};
    constexpr float wind[3][2]{{1.f,0.f},{1.36f,.28f},{.85f,-.18f}};
    constexpr float extinction[3]{.82f,.075f,.40f};
    const bool authored=layers.geometry[0][1]>layers.geometry[0][0];
    const float convection=std::clamp(sky.camera_world[3],0.f,1.f);
    const float weather_weight[3]{1.f,1.f-.65f*convection,convection};
    for(unsigned i=0;i<NORTHSTARCPP_RENDER_CLOUD_LAYERS;++i) {
        if(authored && layers.dynamics[i][3]<=.5f)continue;
        auto const& geometry=authored?layers.geometry[i]:defaults[i];
        const float thickness=geometry[1]-geometry[0];
        const float coverage=authored?geometry[2]:sky.cloud[0];
        const float amount=std::min(1.65f,coverage*geometry[3]*weather_weight[i]*
            extinction[i]*std::clamp(thickness/(defaults[i][1]-defaults[i][0]),0.f,2.f));
        const float downstream=authored?layers.dynamics[i][0]:wind[i][0];
        const float rightward=authored?layers.dynamics[i][1]:wind[i][1];
        result.cloud_layers[i]={500.f*(geometry[0]+geometry[1]),amount,
            sky.wind_world[0]*downstream+sky.wind_world[1]*rightward,
            sky.wind_world[1]*downstream-sky.wind_world[0]*rightward};
    }
    return result;
}
} // namespace northstarcpp::render
