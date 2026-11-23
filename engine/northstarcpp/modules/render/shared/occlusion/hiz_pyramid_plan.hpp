#pragma once
// NorthStarCpp Hi-Z preparation contract: backend-neutral mip topology,
// conservative depth reduction and Render Graph resource dependencies.
// GPU kernels are in hiz_reduce.comp / hiz_reduce.hlsl. This plan does not
// submit commands, read GPU depth or decide live draw visibility.
#include "../graph/render_graph.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>
namespace northstarcpp::render {
struct HiZMip {std::uint32_t width=0,height=0;};
inline std::vector<HiZMip> hiz_mip_sizes(std::uint32_t width,std::uint32_t height) {
    if(!width||!height||width>16384||height>16384)
        throw std::invalid_argument("Unsupported Hi-Z source size");
    std::vector<HiZMip> sizes;
    do {
        width=(width+1u)/2u;
        height=(height+1u)/2u;
        sizes.push_back({width,height});
    } while(width>1||height>1);
    return sizes;
}
struct HiZGraphPlan {
    std::vector<ResourceId> mips;
    std::vector<PassId> passes;
};
inline HiZGraphPlan append_hiz_graph(RenderGraph& graph,
                                    ResourceId scene_depth,
                                    std::uint32_t width,std::uint32_t height) {
    if(scene_depth>=graph.resources().size()||
       graph.resources()[scene_depth].kind!=ResourceKind::Image)
        throw std::invalid_argument("Hi-Z source must be a depth image");
    const auto sizes=hiz_mip_sizes(width,height);
    HiZGraphPlan out{};
    out.mips.reserve(sizes.size());out.passes.reserve(sizes.size());
    auto previous=scene_depth;
    for(std::size_t index=0;index<sizes.size();++index) {
        auto target=graph.add_resource(
            "hiz/mip/"+std::to_string(index),false,ResourceAccess::Undefined,
            ResourceKind::Image);
        auto pass=graph.add_pass({
            "hiz/reduce/"+std::to_string(index),
            {previous},{target},out.passes.empty()?std::vector<PassId>{}:
                std::vector<PassId>{out.passes.back()},
            {{previous,ResourceAccess::ShaderRead},
             {target,ResourceAccess::StorageWrite}}
        });
        out.mips.push_back(target);out.passes.push_back(pass);
        previous=target;
    }
    return out;
}
// Reference reduction: conventional depth MAX is conservative (farthest
// occluder); reversed-Z MIN is conservative. Never reject on nonfinite depth.
inline float hiz_reduce_2x2(float a,float b,float c,float d,bool reversed_z) noexcept {
    const float values[]{a,b,c,d};
    for(float v:values)if(!std::isfinite(v))return reversed_z?0.f:1.f;
    return reversed_z?std::min(std::min(a,b),std::min(c,d)):
                      std::max(std::max(a,b),std::max(c,d));
}
struct HiZTemporalHistory {
    std::uint64_t generation=0;
    std::uint32_t width=0,height=0,valid_frames=0;
    // A camera cut, resize or scene replacement must not reuse old depth.
    void begin_frame(std::uint32_t w,std::uint32_t h,
                     std::uint64_t scene_generation,bool camera_cut) noexcept {
        if(camera_cut||w!=width||h!=height||generation!=scene_generation) {
            valid_frames=0;width=w;height=h;generation=scene_generation;
        }
    }
    void published() noexcept {
        valid_frames=std::min<std::uint32_t>(valid_frames+1,2);
    }
    bool eligible_for_occlusion() const noexcept {return valid_frames>=2;}
};
} // namespace northstarcpp::render
