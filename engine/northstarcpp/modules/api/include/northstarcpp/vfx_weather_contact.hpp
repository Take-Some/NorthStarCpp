#pragma once
// Shared weather-to-surface contact: no renderer or physics provider ABI.
#include <northstarcpp/scene.hpp>
namespace northstarcpp {
struct WeatherSurfaceContact {
    Vector3 position{};
    Vector3 normal{0.f,1.f,0.f};
    bool valid=false;
};
}
