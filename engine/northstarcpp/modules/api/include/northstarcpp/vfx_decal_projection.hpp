#pragma once
// CPU geometry projection kernel used to create depth-tested decals in the
// provider-neutral Materials V2 pass. The projector clips *actual surface
// triangles* against a local oriented box (not a camera-facing flat quad).
// No physics query, damage or scene mutation occurs in this module.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace northstarcpp::vfx {
struct DecalPoint {float x=0,y=0,z=0;};
struct DecalVertex {
    DecalPoint point{};
    float u=0,v=0,d=0;
};
struct DecalProjection {
    DecalPoint center{},normal{0,1,0};
    float half_width=.05f,half_height=.05f,half_depth=.055f;
    DecalPoint forward{}; // Optional authored sole direction.
};
struct DecalProjectedVertex {
    DecalPoint point{};
    float u=0,v=0;
};
inline bool valid(DecalPoint a) noexcept {
    return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);
}
inline DecalPoint add(DecalPoint a,DecalPoint b) noexcept {
    return {a.x+b.x,a.y+b.y,a.z+b.z};
}
inline DecalPoint sub(DecalPoint a,DecalPoint b) noexcept {
    return {a.x-b.x,a.y-b.y,a.z-b.z};
}
inline DecalPoint mul(DecalPoint a,float s) noexcept {
    return {a.x*s,a.y*s,a.z*s};
}
inline float dot(DecalPoint a,DecalPoint b) noexcept {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}
inline DecalPoint cross(DecalPoint a,DecalPoint b) noexcept {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline DecalPoint normalized(DecalPoint a) noexcept {
    auto const length=std::sqrt(dot(a,a));
    return length>1e-6f?mul(a,1.f/length):DecalPoint{0,0,0};
}
inline bool valid(DecalProjection const& p) noexcept {
    return valid(p.center)&&valid(p.normal)&&
        dot(p.normal,p.normal)>.25f &&
        std::isfinite(p.half_width)&&p.half_width>=.008f&&p.half_width<=2.f &&
        std::isfinite(p.half_height)&&p.half_height>=.008f&&p.half_height<=2.f &&
        std::isfinite(p.half_depth)&&p.half_depth>.001f&&p.half_depth<=.5f;
}
// Returns appended triangle count; 0 if outside the projector, degenerate,
// or facing away. Each triangle is UV clipped to [0,1] and slightly offset
// along the hit normal to avoid coplanar Z-fighting.
inline std::size_t project_triangle(DecalProjection const& projection,
    std::array<DecalPoint,3> const& triangle,
    std::vector<DecalProjectedVertex>& out,
    std::size_t max_vertices=1536) {
    if(!valid(projection)||out.size()>max_vertices-3u)return 0;
    for(auto const p:triangle)if(!valid(p))return 0;
    auto const normal=normalized(projection.normal);
    auto const edge_a=sub(triangle[1],triangle[0]);
    auto const edge_b=sub(triangle[2],triangle[0]);
    auto const tri_normal=normalized(cross(edge_a,edge_b));
    // Skip geometry whose plane is almost perpendicular to the collision
    // normal; thin adjacent walls must not receive a floor shot.
    if(std::abs(dot(normal,tri_normal))<.35f)return 0;
    auto const guide=std::abs(normal.y)>.92f?
        DecalPoint{1.f,0.f,0.f}:DecalPoint{0.f,1.f,0.f};
    const auto forward=sub(projection.forward,mul(normal,dot(projection.forward,normal)));
    const auto tangent=dot(forward,forward)>.01f?
        normalized(cross(forward,normal)):normalized(cross(guide,normal));
    const auto bitangent=normalized(cross(normal,tangent));
    std::vector<DecalVertex> poly;
    poly.reserve(12);
    for(auto const p:triangle) {
        auto const delta=sub(p,projection.center);
        poly.push_back({p,
            dot(delta,tangent)/(2.f*projection.half_width)+.5f,
            dot(delta,bitangent)/(2.f*projection.half_height)+.5f,
            dot(delta,normal)/projection.half_depth});
    }
    const auto clip=[&](float limit,int coord,float sign) {
        if(poly.empty())return;
        std::vector<DecalVertex> next;
        next.reserve(12);
        auto val=[&](DecalVertex const& v) {
            return sign*(coord==0?v.u:coord==1?v.v:v.d);
        };
        auto lerp=[](DecalVertex const& a,DecalVertex const& b,float t) {
            return DecalVertex{add(a.point,mul(sub(b.point,a.point),t)),
                a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t,
                a.d+(b.d-a.d)*t};
        };
        auto prev=poly.back();
        auto prevInside=val(prev)<=limit;
        for(auto const cur:poly) {
            const auto currInside=val(cur)<=limit;
            if(prevInside!=currInside) {
                const auto t=std::clamp(
                    (limit-val(prev))/(val(cur)-val(prev)),0.f,1.f);
                next.push_back(lerp(prev,cur,t));
            }
            if(currInside)next.push_back(cur);
            prev=cur;prevInside=currInside;
        }
        poly=std::move(next);
    };
    clip(0.f,0,-1.f);clip(1.f,0,1.f);
    clip(0.f,1,-1.f);clip(1.f,1,1.f);
    clip(1.f,2,-1.f);clip(1.f,2,1.f);
    if(poly.size()<3)return 0;
    const auto triangles=poly.size()-2;
    if(out.size()+triangles*3>max_vertices)return 0;
    const auto begin=out.size();
    for(std::size_t i=1;i+1<poly.size();++i) {
        for(auto const& v:{poly[0],poly[i],poly[i+1]}) {
            auto const point=add(v.point,mul(normal,.0025f));
            out.push_back({point,std::clamp(v.u,0.f,1.f),
                std::clamp(v.v,0.f,1.f)});
        }
    }
    return (out.size()-begin)/3u;
}
} // namespace northstarcpp::vfx
