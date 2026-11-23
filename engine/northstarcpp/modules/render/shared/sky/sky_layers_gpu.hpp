#pragma once
#include <northstarcpp/render_sky_layers_api.h>
#include <cmath>
#include <stdexcept>
namespace northstarcpp::render {
static_assert(sizeof(NorthStarGpuCloudLayer)==32,"Cloud GPU band ABI mismatch");
static_assert(sizeof(NorthStarGpuCloudLayers)==96,"GPU sky bands must be 96 bytes");
inline void validate_sky_layers(NorthStarGpuCloudLayers const& layers) {
    for(unsigned i=0;i<NORTHSTARCPP_RENDER_CLOUD_LAYERS;++i) {
        auto const& geometry=layers.geometry[i];
        auto const& dynamics=layers.dynamics[i];
        for(float value:geometry)
            if(!std::isfinite(value))
                throw std::invalid_argument("Non-finite cloud geometry");
        for(float value:dynamics)
            if(!std::isfinite(value))
                throw std::invalid_argument("Non-finite cloud dynamics");
        if(dynamics[3]<0.f || dynamics[3]>1.f ||
           geometry[0]<0.f || geometry[1]>30.f ||
           geometry[0]>=geometry[1] ||
           geometry[2]<0.f || geometry[2]>1.f ||
           geometry[3]<0.f || geometry[3]>4.f ||
           std::abs(dynamics[0])>5.f ||
           std::abs(dynamics[1])>5.f ||
           dynamics[2]<0.f || dynamics[2]>4.f)
            throw std::invalid_argument("GPU authored cloud band out of range");
    }
}
} // namespace northstarcpp::render
