// NorthStarCpp — canonical spatial helpers shared by providers.
// This extends the existing math library; it does not redefine float3/matrices.
#pragma once
#include <northstarcpp/core/math.hpp>
#include <cmath>
#include <algorithm>

namespace northstarcpp::math {
inline constexpr float lerp(float a,float b,float t) noexcept {
    return a+(b-a)*t;
}
struct double3 {
    core::f64 x=0.0, y=0.0, z=0.0;
};

inline constexpr double3 operator+(double3 a,double3 b) noexcept {
    return {a.x+b.x,a.y+b.y,a.z+b.z};
}
inline constexpr double3 operator-(double3 a,double3 b) noexcept {
    return {a.x-b.x,a.y-b.y,a.z-b.z};
}
inline constexpr double3 operator*(double3 a,double factor) noexcept {
    return {a.x*factor,a.y*factor,a.z*factor};
}
inline constexpr double3 operator*(double factor,double3 a) noexcept {
    return a*factor;
}
inline constexpr double dot(double3 a,double3 b) noexcept {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}
inline constexpr double3 cross(double3 a,double3 b) noexcept {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline bool finite(double3 p) noexcept {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
inline bool finite(float3 const& p) noexcept {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
// Matches the old Vulkan CSM tiny-vector guard without repeated algorithms.
inline double3 unit(double3 v,double3 fallback={0.0,1.0,0.0}) noexcept {
    if (!finite(v)) return fallback;
    const auto sq=dot(v,v);
    return sq>1.e-20 && std::isfinite(sq) ? v*(1.0/std::sqrt(sq)) : fallback;
}
// Local float normalization with an explicit zero-vector fallback.
inline float3 unit(float3 const& v,float3 const& fallback={0.f,0.f,1.f},
                   float min_length=1.e-4f) noexcept {
    if (!finite(v) || !finite(fallback) || !std::isfinite(min_length) || min_length<0.f)
        return fallback;
    const float sq=v.x*v.x+v.y*v.y+v.z*v.z;
    if (!std::isfinite(sq) || sq<=min_length*min_length) return fallback;
    const float inv=1.f/std::sqrt(sq);
    return {v.x*inv,v.y*inv,v.z*inv};
}
inline float3 translation(float4x4 const& matrix) noexcept {
    return {matrix.elements[3][0],matrix.elements[3][1],matrix.elements[3][2]};
}
} // namespace northstarcpp::math
