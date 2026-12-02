#pragma once
#include "viewport_weapon_fx_projected.hpp"
#include <northstarcpp/world_foundation.hpp>
#include <map>
namespace northstarcpp::viewport_detail {
inline auto const& sand_footprint_atlas() {
    static const auto pixels=[] {
        std::vector<std::uint8_t> out(576u*96u*4u);
        for(int band=0;band<6;++band)for(int y=0;y<96;++y)for(int x=0;x<96;++x) {
            const float u=(x+.5f)/48.f-1.f,v=(y+.5f)/48.f-1.f;
            // Rounded toe, tapered waist and separate heel tread.
            const float toe=1.f-(u*u/.78f+(v-.32f)*(v-.32f)/.40f);
            const float heel=1.f-(u*u/.50f+(v+.60f)*(v+.60f)/.15f);
            const float mid=1.f-(u*u/.38f+(v+.10f)*(v+.10f)/.26f);
            const float shape=std::clamp(std::max({toe,heel,mid})*6.f,0.f,1.f);
            const float tread=.64f+.36f*std::pow(std::abs(std::sin(v*29.f+std::abs(u)*6.f)),3.f);
            const float edge=std::clamp(std::max({toe,heel,mid})*18.f,0.f,1.f);
            auto k=4u*(y*576u+band*96u+x);
            out[k]=115;out[k+1]=87;out[k+2]=55;
            out[k+3]=std::uint8_t(shape*tread*edge*(band+1)/6.f*105.f);
        }
        return out;
    }();return pixels;
}
inline std::size_t append_sand_footprints(
    FpsWeaponEffects const& fx, CameraPose const& camera,
    std::map<world::ChunkKey,world::TerrainChunk> const* chunks,
    ViewportFrameScratch& scratch,std::vector<NorthStarMaterialBatch>& materials,
    std::vector<NorthStarMaterialBatchV2>& variants,std::vector<char const*>& keys) {
    if(!chunks||chunks->empty())return 0;
    auto& dst=scratch.sand_footprint_vertices;dst.clear();
    struct Tile {world::TerrainChunk const* c;float x0,x1,z0,z1;};
    std::vector<Tile> tiles;tiles.reserve(chunks->size());
    for(auto const& [key,c]:*chunks) {
        if(c.render.vertices.empty())continue;
        float x0=1.e30f,x1=-1.e30f,z0=1.e30f,z1=-1.e30f;
        for(auto const& v:c.render.vertices) {
            const float x=float(c.anchor.x+v.position.x),z=float(c.anchor.z+v.position.z);
            x0=std::min(x0,x);x1=std::max(x1,x);z0=std::min(z0,z);z1=std::max(z1,z);
        }
        tiles.push_back({&c,x0,x1,z0,z1});
    }
    std::vector<vfx::DecalProjectedVertex> projected;projected.reserve(96);
    unsigned processed=0;
    auto const& marks=fx.decals().decals();
    // Newest visible steps first; no frame-wide O(world triangles * marks).
    for(auto it=marks.rbegin();it!=marks.rend()&&processed<128;++it) {
        auto const& m=*it;
        if(!m.footprint||m.opacity()<.03f)continue;
        auto const dx=m.position.x-camera.position.x,dz=m.position.z-camera.position.z;
        if(dx*dx+dz*dz>45.f*45.f)continue;
        ++processed;projected.clear();
        vfx::DecalProjection p{};
        p.center={m.position.x,m.position.y,m.position.z};
        p.normal={m.normal.x,m.normal.y,m.normal.z};
        p.forward={m.forward.x,m.forward.y,m.forward.z};
        p.half_width=m.width*.5f;p.half_height=m.height*.5f;p.half_depth=.20f;
        constexpr float spread=.31f;
        for(auto const& tile:tiles) {
            if(m.position.x+spread<tile.x0||m.position.x-spread>tile.x1||
               m.position.z+spread<tile.z0||m.position.z-spread>tile.z1)continue;
            auto const& c=*tile.c;auto const& mesh=c.render;
            for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
                std::array<vfx::DecalPoint,3> tri{};
                for(unsigned k=0;k<3;++k) {
                    auto const& a=mesh.vertices[mesh.indices[i+k]].position;
                    tri[k]={float(c.anchor.x+a.x),float(c.anchor.y+a.y),float(c.anchor.z+a.z)};
                }
                if(std::min({tri[0].x,tri[1].x,tri[2].x})>p.center.x+spread||
                   std::max({tri[0].x,tri[1].x,tri[2].x})<p.center.x-spread||
                   std::min({tri[0].z,tri[1].z,tri[2].z})>p.center.z+spread||
                   std::max({tri[0].z,tri[1].z,tri[2].z})<p.center.z-spread)continue;
                vfx::project_triangle(p,tri,projected,96);
            }
        }
        const auto band=std::clamp(int(m.opacity()*6.f),0,5);
        for(auto const& a:projected) {
            float u=m.left?1.f-a.u:a.u;
            dst.push_back({a.point.x,a.point.y,a.point.z,m.normal.x,m.normal.y,m.normal.z,
                (band+u)/6.f,a.v});
        }
    }
    if(dst.empty())return 0;
    auto const& atlas=sand_footprint_atlas();
    NorthStarMaterialBatch layer{};
    layer.vertices=dst.data();layer.vertex_count=std::uint32_t(dst.size());
    layer.base_color[0]=layer.base_color[1]=layer.base_color[2]=layer.base_color[3]=1.f;
    layer.roughness=1.f;layer.unlit=1u;
    layer.textures[0]={atlas.data(),576u,96u,std::uint32_t(atlas.size())};
    NorthStarMaterialBatchV2 variant{};variant.material=layer;variant.blend_mode=2u;variant.opacity=1.f;
    materials.push_back(layer);variants.push_back(variant);keys.push_back("NorthStar/terrain/sand_footprint");
    return dst.size()/3u;
}
}
