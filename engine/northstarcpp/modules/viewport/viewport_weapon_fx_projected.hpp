#pragma once
// Provider-neutral projected impact decals for actual world/material geometry.
// Unlike billboard impact marks, this path clips source triangles to an
// oriented impact volume and submits depth-tested translucent triangles.
// No skinned-body remapping, physics queries or scene mutations.
#include "viewport_weapon_fx_sprites.hpp"
#include <northstarcpp/vfx_decal_projection.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace northstarcpp::viewport_detail {
inline std::size_t append_projected_impact_decals(
    FpsWeaponEffects const& fx,
    ViewportFrameScratch& scratch,
    std::vector<NorthStarMaterialBatch>& materials,
    std::vector<NorthStarMaterialBatchV2>& variants,
    std::vector<char const*>& keys) {
    constexpr std::size_t max_scan_vertices=240000;
    constexpr std::size_t max_output_vertices=1536;
    constexpr std::size_t max_projectors=8;
    const auto base_materials=materials.size();
    auto& output=scratch.projected_decal_vertices;
    output.clear();
    std::size_t emitted=0,scanned=0,projectors=0;
    std::vector<vfx::DecalProjectedVertex> projected;
    projected.reserve(max_output_vertices);
    for(auto const& mark:fx.decals().decals()) {
        if(mark.footprint || mark.opacity()<.04f || !mark.position.valid() ||
           !mark.normal.valid())continue;
        if(++projectors>max_projectors || output.size()>=max_output_vertices)
            break;
        vfx::DecalProjection decal{};
        decal.center={mark.position.x,mark.position.y,mark.position.z};
        decal.normal={mark.normal.x,mark.normal.y,mark.normal.z};
        decal.half_width=std::clamp(mark.width*.875f,.015f,.2f);
        decal.half_height=std::clamp(mark.height*.875f,.015f,.2f);
        // Sphere-sweep hit fractions report the sphere center, not exact
        // triangle contact. A conservative depth tolerance intersects it.
        decal.half_depth=.125f;
        if(!vfx::valid(decal))continue;
        const auto spread=(decal.half_width+decal.half_height)*1.5f+
            decal.half_depth;
        const auto old=projected.size();
        // World-space material triangles are already assembled by the
        // Viewport this frame; cap work rather than O(N) per decal indefinitely.
        for(std::size_t k=0;k<base_materials && scanned<max_scan_vertices;++k) {
            auto const& batch=materials[k];
            if(!batch.vertices || batch.vertex_count%3u ||
               batch.unlit || variants[k].blend_mode!=0)continue;
            for(std::size_t i=0;i+2<batch.vertex_count &&
                scanned<max_scan_vertices;i+=3) {
                scanned+=3;
                std::array<vfx::DecalPoint,3> tri{};
                for(int j=0;j<3;++j) {
                    const auto& v=batch.vertices[i+j];
                    tri[j]={v.x,v.y,v.z};
                }
                // Triangle-vs-decal AABB, not vertex-in-box: a large floor
                // triangle can cover the impact while all 3 corners are far.
                const auto bounds=[&](float x,float y,float z) {
                    const float minv=std::min({x,y,z});
                    const float maxv=std::max({x,y,z});
                    return std::array<float,2>{minv,maxv};
                };
                auto const bx=bounds(tri[0].x,tri[1].x,tri[2].x);
                auto const by=bounds(tri[0].y,tri[1].y,tri[2].y);
                auto const bz=bounds(tri[0].z,tri[1].z,tri[2].z);
                if(bx[0]>decal.center.x+spread||
                   bx[1]<decal.center.x-spread||
                   by[0]>decal.center.y+spread||
                   by[1]<decal.center.y-spread||
                   bz[0]>decal.center.z+spread||
                   bz[1]<decal.center.z-spread)continue;
                const auto room=max_output_vertices-output.size();
                if(room<3)break;
                const auto count=vfx::project_triangle(
                    decal,tri,projected,old+room);
                if(count==0)continue;
            }
        }
        if(projected.size()>old) {
            const auto normal=vfx::normalized(decal.normal);
            const auto a=std::clamp(mark.opacity(),0.f,1.f);
            const auto band=std::clamp(int(a*6.f),0,5);
            const auto first=output.size();
            for(std::size_t i=old;i<projected.size();++i) {
                auto const& v=projected[i];
                output.push_back(NorthStarMaterialVertex{
                    v.point.x,v.point.y,v.point.z,
                    normal.x,normal.y,normal.z,
                    (float(band)+v.u)/6.f,v.v});
            }
            emitted+=(output.size()-first)/3u;
            scratch.projected_decal_origins.push_back({
                mark.position.x,mark.position.y,mark.position.z});
        }
    }
    if(output.empty())return 0;
    auto const& image=firearm_sprite_atlases()[5];
    NorthStarMaterialBatch layer{};
    layer.vertices=output.data();
    layer.vertex_count=static_cast<std::uint32_t>(output.size());
    layer.base_color[0]=layer.base_color[1]=layer.base_color[2]=1.f;
    layer.base_color[3]=1.f;
    layer.roughness=1.f;layer.unlit=1u;
    layer.textures[0]={image.data(),576u,96u,
        static_cast<std::uint32_t>(image.size())};
    NorthStarMaterialBatchV2 variant{};
    variant.material=layer;
    variant.blend_mode=2u;
    variant.opacity=1.f;
    materials.push_back(layer);
    variants.push_back(variant);
    keys.push_back("NorthStar/weapon/impact/projected");
    return emitted;
}
} // namespace northstarcpp::viewport_detail
