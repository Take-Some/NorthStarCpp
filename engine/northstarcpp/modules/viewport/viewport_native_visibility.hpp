#pragma once
// Conservative full-resolution native mesh frustum prepass.
// Reject ONLY when the entire transformed local bounds sphere is outside.
// Large surfaces crossing the near plane remain visible; no triangle-level
// rejection, mesh decimation, material changes or physics residency effects.
#include "../render/shared/occlusion/visibility_pass.hpp"
#include <northstarcpp/mesh_asset.hpp>
#include <northstarcpp/render_plugin.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace northstarcpp::viewport_detail {
inline render::VisibilitySphere native_visibility_sphere(
    MeshAsset const& mesh,NorthStarRenderCube const& cube,
    Vector3 world_translation,float scale) noexcept
{
    auto const& lo=mesh.minimum;
    auto const& hi=mesh.maximum;
    auto const cx=(double(lo.x)+double(hi.x))*.5;
    auto const cy=(double(lo.y)+double(hi.y))*.5;
    auto const cz=(double(lo.z)+double(hi.z))*.5;
    auto const ex=std::abs(double(hi.x)-double(lo.x))*.5;
    auto const ey=std::abs(double(hi.y)-double(lo.y))*.5;
    auto const ez=std::abs(double(hi.z)-double(lo.z))*.5;
    auto const* r=cube.rotation;
    auto const factor=double(scale);
    const double x=world_translation.x+factor*(r[0]*cx+r[1]*cy+r[2]*cz);
    const double y=world_translation.y+factor*(r[3]*cx+r[4]*cy+r[5]*cz);
    const double z=world_translation.z+factor*(r[6]*cx+r[7]*cy+r[8]*cz);
    // The world-axis extents of a transformed AABB enclose all eight corners,
    // regardless of nonuniform scale, reflections or skew in the matrix.
    const double rx=std::abs(factor)*(std::abs(double(r[0]))*ex+
        std::abs(double(r[1]))*ey+std::abs(double(r[2]))*ez);
    const double ry=std::abs(factor)*(std::abs(double(r[3]))*ex+
        std::abs(double(r[4]))*ey+std::abs(double(r[5]))*ez);
    const double rz=std::abs(factor)*(std::abs(double(r[6]))*ex+
        std::abs(double(r[7]))*ey+std::abs(double(r[8]))*ez);
    double radius=std::sqrt(rx*rx+ry*ry+rz*rz);
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||
       !std::isfinite(radius)||radius>double(std::numeric_limits<float>::max())||
       x>double(std::numeric_limits<float>::max())||
       x<-double(std::numeric_limits<float>::max())||
       y>double(std::numeric_limits<float>::max())||
       y<-double(std::numeric_limits<float>::max())||
       z>double(std::numeric_limits<float>::max())||
       z<-double(std::numeric_limits<float>::max()))
        return {0.f,0.f,0.f,std::numeric_limits<float>::quiet_NaN()};
    // Round the radius outward to absorb float conversion error and animation-
    // free imported model quantization at a large world coordinate.
    radius=std::nextafter(radius+1.e-3, std::numeric_limits<double>::infinity());
    return {float(x),float(y),float(z),float(radius)};
}
} // namespace northstarcpp::viewport_detail
