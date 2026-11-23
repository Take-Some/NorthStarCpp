#pragma once
// Frame-rate-independent barycentric 2D pose weights.
// Stateless: supports 45-degree/90-degree/forward/backward gait samples,
// nonrectangular authoring layouts and missing corners.
#include <northstarcpp/animation_graph.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace northstarcpp::animation {
struct BlendWeight2D { std::size_t index=0;float weight=0.f; };
inline std::vector<BlendWeight2D> blend_weights_2d(
    std::vector<AnimationBlendPoint2D> const& points,float x,float y) {
    if(points.empty() || !std::isfinite(x) || !std::isfinite(y))return {};
    const auto distance2=[&](std::size_t i){
        float dx=x-points[i].x,dy=y-points[i].y;
        return dx*dx+dy*dy;
    };
    std::size_t closest=0;
    for(std::size_t i=1;i<points.size();++i)
        if(distance2(i)<distance2(closest))closest=i;
    if(distance2(closest)<1.e-9f)return {{closest,1.f}};
    // Prefer a compact triangle containing the requested velocity, so
    // intermediate directions genuinely mix three authored source poses.
    float best_area=1.e30f;
    std::array<BlendWeight2D,3> best{};
    bool found=false;
    for(std::size_t i=0;i<points.size();++i)
        for(std::size_t j=i+1;j<points.size();++j)
            for(std::size_t k=j+1;k<points.size();++k) {
                auto const& a=points[i];auto const& b=points[j];auto const& c=points[k];
                float det=(b.x-a.x)*(c.y-a.y)-(c.x-a.x)*(b.y-a.y);
                if(std::abs(det)<1.e-6f)continue;
                float u=((x-a.x)*(c.y-a.y)-(c.x-a.x)*(y-a.y))/det;
                float v=((b.x-a.x)*(y-a.y)-(x-a.x)*(b.y-a.y))/det;
                float w=1.f-u-v;
                if(u<-.00001f||v<-.00001f||w<-.00001f)continue;
                float area=std::abs(det);
                if(area<best_area) {
                    best_area=area;
                    best={BlendWeight2D{i,std::max(0.f,w)},
                          BlendWeight2D{j,std::max(0.f,u)},
                          BlendWeight2D{k,std::max(0.f,v)}};
                    found=true;
                }
            }
    if(found) {
        std::vector<BlendWeight2D> result;
        float total=best[0].weight+best[1].weight+best[2].weight;
        for(auto const& sample:best)
            if(sample.weight>1.e-5f)result.push_back({sample.index,sample.weight/total});
        return result;
    }
    // Outside the convex hull, project onto the nearest edge segment.
    // This prevents extrapolated bone rotations and impossible stride.
    float best_dist=distance2(closest);
    std::size_t lhs=closest,rhs=closest;
    float t=0.f;
    for(std::size_t i=0;i<points.size();++i)
        for(std::size_t j=i+1;j<points.size();++j) {
            float dx=points[j].x-points[i].x,dy=points[j].y-points[i].y;
            float len2=dx*dx+dy*dy;
            if(len2<1.e-8f)continue;
            float f=std::clamp(((x-points[i].x)*dx+
                (y-points[i].y)*dy)/len2,0.f,1.f);
            float ox=x-points[i].x-f*dx;
            float oy=y-points[i].y-f*dy;
            float dist=ox*ox+oy*oy;
            if(dist<best_dist){best_dist=dist;lhs=i;rhs=j;t=f;}
        }
    if(lhs==rhs||t<1.e-6f)return {{lhs,1.f}};
    if(t>1.f-1.e-6f)return {{rhs,1.f}};
    return {{lhs,1.f-t},{rhs,t}};
}
} // namespace northstarcpp::animation
