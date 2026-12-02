#pragma once
#include <northstarcpp/material.hpp>
#include <northstarcpp/mesh_asset.hpp>
#include <northstarcpp/sky_wind.hpp>
#include <algorithm>
#include <cmath>

namespace northstarcpp::render::weather {
inline float dot(Vector3 const& a,Vector3 const& b) noexcept {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}

struct FoliageWindDeformer {
    Vector3 bend{0.f,0.f,0.f};
    Vector3 height_gradient{0.f,0.f,0.f};
    float anchor_y=0.f;
    float inverse_height=0.f;

    void apply(float local_y,Vector3& position,Vector3& normal) const noexcept {
        const float h=std::clamp((local_y-anchor_y)*inverse_height,0.f,1.f);
        const float weight=h*h*(3.f-2.f*h);
        position.x+=bend.x*weight;
        position.y+=bend.y*weight;
        position.z+=bend.z*weight;
        // The deformation is a shear in the plant's root plane. Use the
        // inverse transpose of its Jacobian to keep lighting attached.
        const float slope=6.f*h*(1.f-h)*dot(bend,normal);
        if(slope==0.f)return;
        const Vector3 tilted{normal.x-height_gradient.x*slope,
            normal.y-height_gradient.y*slope,normal.z-height_gradient.z*slope};
        const float length=std::hypot(tilted.x,tilted.y,tilted.z);
        if(length>0.f)normal={tilted.x/length,tilted.y/length,tilted.z/length};
    }
};

inline FoliageWindDeformer make_foliage_wind_deformer(
    FoliageWindResponse const& material,SkyWindSample const& wind,double seconds,
    MeshAsset const& mesh,NorthStarRenderCube const& world,Vector3 position) noexcept {
    const float anchor=mesh.minimum.y+(mesh.maximum.y-mesh.minimum.y)*material.anchor;
    const float height=mesh.maximum.y-anchor;
    if(height<=.0001f)return {};

    auto const* r=world.rotation;
    const Vector3 up{r[5]*r[6]-r[8]*r[3],r[8]*r[0]-r[2]*r[6],
        r[2]*r[3]-r[5]*r[0]};
    const float length=std::hypot(up.x,up.y,up.z);
    if(length<=.0001f)return {};
    const Vector3 plane{up.x/length,up.y/length,up.z/length};
    const float world_height=height*world.size*dot(plane,{r[1],r[4],r[7]});
    if(std::abs(world_height)<=.0001f)return {};
    FoliageWindDeformer result{{0.f,0.f,0.f},
        {plane.x/world_height,plane.y/world_height,plane.z/world_height},anchor,1.f/height};
    // Calm foliage still needs its root/height geometry for GPU player
    // interaction. Wind magnitude must not disable that independent field.
    if(wind.speed_mps<=.0001)return result;

    const float x=float(wind.x_mps);
    const float z=float(wind.z_mps);
    const double phase=seconds*1.8+double(position.x)*.27+double(position.z)*.19;
    // Large-scale crown lean with coherent gust-driven oscillations. A more
    // energetic response is required for severe weather: at ~40 m/s a mature
    // 6 m crown should visibly move rather than only tremble by centimetres.
    // Leaf/branch stiffness and max_bend_m remain the authored safety bounds.
    const float flutter=.17f*float(std::sin(phase*1.87));
    const float sway=1.f+.34f*float(std::sin(phase));
    const float mass_response=material.strength*(1.f-material.stiffness)*.045f;
    Vector3 bend{x*sway+z*flutter,0.f,z*sway-x*flutter};
    const float perpendicular=dot(plane,bend);
    bend={bend.x-plane.x*perpendicular,-plane.y*perpendicular,bend.z-plane.z*perpendicular};
    // Vertical updrafts drive flexible canopy flutter, not rigid trunk lift.
    const float leaf_response=std::clamp((.45f-material.stiffness)*2.8f,0.f,1.f);
    const float vertical_flutter=std::clamp(
        float(wind.y_mps)*material.strength*(1.f-material.stiffness)*.02f,
        -.45f,.45f)*leaf_response*float(std::sin(phase*3.1));
    bend.y+=vertical_flutter;
    const float magnitude=std::hypot(bend.x,bend.y,bend.z);
    if(magnitude<=.0001f)return result;
    const float scale=std::min(mass_response,material.max_bend_m/magnitude);
    result.bend={bend.x*scale,bend.y*scale,bend.z*scale};
    return result;
}
} // namespace northstarcpp::render::weather
