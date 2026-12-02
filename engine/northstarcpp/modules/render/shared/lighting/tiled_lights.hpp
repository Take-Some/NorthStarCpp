#pragma once
// Conservative CPU tile classification for D3D12 and Vulkan deferred lighting.
// Each screen-space tile stores its candidate lights. No depth-based rejection:
// a partially visible sphere must never disappear behind a depth discontinuity.
#include <northstarcpp/render_lights_api.h>
#include <northstarcpp/render_plugin.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace northstarcpp::render {
inline constexpr std::uint32_t light_tile_width = 32;
inline constexpr std::uint32_t max_lights_per_tile = 64;
inline constexpr std::uint32_t light_tile_stride = 1 + max_lights_per_tile;
inline constexpr std::uint32_t overflow_light_tile = 0xffffffffu;
struct TileLightGrid {
    std::uint32_t columns = 0, rows = 0, fallback_tiles = 0;
    // [count, light index * 64] for every tile.
    // overflow_light_tile means evaluate all dynamic lights, no missed light.
    std::vector<std::uint32_t> indices;
};
struct TileVec3 { double x=0,y=0,z=0; };
inline TileVec3 operator-(TileVec3 a,TileVec3 b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline TileVec3 cross(TileVec3 a,TileVec3 b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline double dot(TileVec3 a,TileVec3 b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
inline TileVec3 normalized(TileVec3 v) {
    double const len=std::sqrt(dot(v,v));
    if(!(len>1.e-12)||!std::isfinite(len))
        throw std::invalid_argument("Invalid tile frustum ray");
    return {v.x/len,v.y/len,v.z/len};
}
inline TileVec3 unproject_ray(const std::array<float,16>& inverse_vp,
                             TileVec3 eye,double sx,double sy) {
    // Row-vector convention: mul(float4(NDC,1), inverse_vp).
    double const p[4]{sx,sy,1.,1.};
    double result[4]{};
    for(int axis=0;axis<4;++axis)
        for(int k=0;k<4;++k)
            result[axis]+=p[k]*static_cast<double>(inverse_vp[k*4+axis]);
    if(std::abs(result[3])<1.e-12||!std::isfinite(result[3]))
        throw std::invalid_argument("Cannot unproject tile");
    return normalized(TileVec3{result[0]/result[3],result[1]/result[3],
                               result[2]/result[3]}-eye);
}
inline bool tile_light_is_global(NorthStarRenderLight const& light) noexcept {
    return light.direction_cone[3] <= NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
}

struct TileLightFrustum {
    TileVec3 center;
    std::array<TileVec3,4> sides;

    bool intersects(TileVec3 light, double radius) const {
        if (dot(center, light) < -radius)
            return false;
        for (const auto& side : sides)
            if (dot(side, light) < -radius)
                return false;
        return true;
    }
};

inline TileLightFrustum tile_light_frustum(TileVec3 tl, TileVec3 tr, TileVec3 br, TileVec3 bl) {
    TileLightFrustum frustum{
        normalized({tl.x+tr.x+br.x+bl.x, tl.y+tr.y+br.y+bl.y, tl.z+tr.z+br.z+bl.z}),
        {normalized(cross(tl,tr)), normalized(cross(tr,br)),
         normalized(cross(br,bl)), normalized(cross(bl,tl))}
    };
    for (auto& side : frustum.sides)
        if (dot(side, frustum.center) < 0)
            side = {-side.x, -side.y, -side.z};
    return frustum;
}

// Bound the actual inward-facing normals across a row, including its partial
// edge tile. The largest possible dot product is attained at a box corner.
// If that corner rejects a sphere, every corresponding tile plane rejects it.
struct TilePlaneBounds {
    TileVec3 low, high;

    void include(TileVec3 n) {
        low = {std::min(low.x,n.x), std::min(low.y,n.y), std::min(low.z,n.z)};
        high = {std::max(high.x,n.x), std::max(high.y,n.y), std::max(high.z,n.z)};
    }
    bool rejects(TileVec3 light, double radius) const {
        TileVec3 const corner{light.x < 0 ? low.x : high.x,
                              light.y < 0 ? low.y : high.y,
                              light.z < 0 ? low.z : high.z};
        return dot(corner, light) < -radius;
    }
};

inline TileLightGrid build_tile_lights(
    std::uint32_t width,std::uint32_t height,
    std::array<float,16> const& inverse_vp,
    std::array<float,3> const& camera_position,
    const NorthStarRenderLight* lights,std::uint32_t count) {
    if(!width||!height||width>16384||height>16384 ||
       (count&&!lights))
        throw std::invalid_argument("Invalid tiled lighting inputs");
    TileLightGrid grid;
    grid.columns=(width+light_tile_width-1)/light_tile_width;
    grid.rows=(height+light_tile_width-1)/light_tile_width;
    auto const total=std::uint64_t(grid.columns)*grid.rows*light_tile_stride;
    if(total>static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()))
        throw std::overflow_error("Tiled light index buffer overflow");
    grid.indices.resize(static_cast<std::size_t>(total),0u);
    if(!count)return grid;
    TileVec3 const eye{camera_position[0],camera_position[1],camera_position[2]};
    // Precompute light/eye vectors once per frame, not once per tile.
    // The candidate lists and conservative sphere/plane rejection remain
    // byte-for-byte identical to the prior algorithm.
    struct PreparedLight {
        TileVec3 center_to_light{};
        double radius=0.;
        bool global=false;
    };
    std::vector<PreparedLight> prepared(count);
    for(std::uint32_t l=0;l<count;++l) {
        auto const& light=lights[l];
        prepared[l].global=tile_light_is_global(light);
        if(!prepared[l].global) {
            prepared[l].center_to_light={
                double(light.position_range[0])-eye.x,
                double(light.position_range[1])-eye.y,
                double(light.position_range[2])-eye.z};
            prepared[l].radius=light.position_range[3];
        }
    }
    std::vector<TileVec3> top(grid.columns + 1), bottom(grid.columns + 1);
    auto fill_rays = [&](std::vector<TileVec3>& rays, std::uint32_t row) {
        double const y = 1. - 2. * std::min(row * light_tile_width, height) / double(height);
        for (std::uint32_t x = 0; x <= grid.columns; ++x) {
            double const nx = 2. * std::min(x * light_tile_width, width) / double(width) - 1.;
            rays[x] = unproject_ray(inverse_vp, eye, nx, y);
        }
    };
    fill_rays(top, 0);
    std::vector<TileLightFrustum> frusta(grid.columns);
    for (std::uint32_t y = 0; y < grid.rows; ++y) {
        fill_rays(bottom, y + 1);
        for (std::uint32_t x = 0; x < grid.columns; ++x)
            frusta[x] = tile_light_frustum(top[x], top[x+1], bottom[x+1], bottom[x]);
        top.swap(bottom);

        TilePlaneBounds upper{frusta.front().sides[0], frusta.front().sides[0]};
        TilePlaneBounds lower{frusta.front().sides[2], frusta.front().sides[2]};
        TilePlaneBounds left{frusta.front().sides[3], frusta.front().sides[3]};
        TilePlaneBounds right{frusta.front().sides[1], frusta.front().sides[1]};
        for (const auto& f : frusta) {
            upper.include(f.sides[0]);
            lower.include(f.sides[2]);
            left.include(f.sides[3]);
            right.include(f.sides[1]);
        }

        auto* row = grid.indices.data() + std::size_t(y) * grid.columns * light_tile_stride;
        std::uint32_t remaining = grid.columns;
        for (std::uint32_t index = 0; index < count && remaining; ++index) {
            const auto& light = prepared[index];
            auto const offset = light.center_to_light;
            // Lateral rejection matters for large worlds: a light far beyond
            // either screen edge must not visit every column of every row.
            // Bound the actual tile planes rather than a separate viewport
            // frustum, preserving conservative results even at partial edges.
            if (!light.global && (upper.rejects(offset, light.radius) ||
                                  lower.rejects(offset, light.radius) ||
                                  left.rejects(offset, light.radius) ||
                                  right.rejects(offset, light.radius)))
                continue;
            for (std::uint32_t x = 0; x < grid.columns; ++x) {
                auto* slot = row + std::size_t(x) * light_tile_stride;
                if (*slot == overflow_light_tile ||
                    (!light.global && !frusta[x].intersects(offset, light.radius)))
                    continue;
                if (*slot == max_lights_per_tile) {
                    *slot = overflow_light_tile;
                    ++grid.fallback_tiles;
                    --remaining;
                } else {
                    slot[1 + (*slot)++] = index;
                }
            }
        }
    }
    return grid;
}
}
