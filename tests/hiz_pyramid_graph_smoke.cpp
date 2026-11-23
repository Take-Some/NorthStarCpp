// Hi-Z reduction and Render Graph dependency staging; no GPU dispatch claim.
#include "../engine/northstarcpp/modules/render/shared/occlusion/hiz_pyramid_plan.hpp"
#include "../engine/northstarcpp/modules/render/shared/occlusion/hiz_candidates.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp::render;
static void expect(bool ok,char const* error) {
    if(!ok)throw std::runtime_error(error);
}
static void check_candidates() {
    auto const vertices = std::array<HiZClipPosition, 3>{
        HiZClipPosition{-.25f,-.25f,.25f,1.f},
        HiZClipPosition{.25f,-.25f,.5f,1.f},
        HiZClipPosition{0.f,.25f,.75f,1.f}
    };
    unsigned reads=0;
    auto clip_at=[&](std::size_t i) {
        ++reads;
        return vertices.at(i);
    };
    auto c=make_hiz_candidate(0,3,vertices.size(),true,.01f,.01f,clip_at);
    expect(reads==3 && c.depth_info[1]==1.f && c.depth_info[0]==.25f &&
           c.bounds_uv[0]<.375f && c.bounds_uv[2]>.625f,
           "Conservative bounds/depth mismatch");
    c=make_hiz_candidate(2,3,vertices.size(),true,0.f,0.f,clip_at);
    expect(reads==3 && c.depth_info[1]==0.f && c.draw[0]==3 &&
           c.draw[1]==1 && c.draw[2]==2,"Invalid range changed indirect fallback");
    c=make_hiz_candidate(0,3,vertices.size(),false,0.f,0.f,clip_at);
    expect(reads==3 && c.depth_info[1]==0.f,"Transparent draw was tested for occlusion");
    c=make_hiz_candidate(0,3,vertices.size(),true,0.f,0.f,
        [](std::size_t) {return HiZClipPosition{0.f,0.f,.5f,0.f};});
    expect(c.depth_info[1]==0.f,"Near-plane crossing was eligible for occlusion");

    auto key=[](std::uint32_t first,std::uint32_t blend,std::uint64_t pipeline) {
        HiZFingerprint f;
        f.append_draw(first,3,blend,pipeline);
        return HiZCandidateKey{f.value(),640,480};
    };
    auto const original=key(0,0,1);
    expect(original==key(0,0,1),"Stable draw rejected");
    expect(!(original==key(0,2,1)),"Changing the blend mode reused an occluder");
    expect(!(original==key(3,0,1)),"Changing the draw range reused old candidates");
    expect(!(original==key(0,0,2)),"Replacing the depth PSO reused an occluder");
    expect(!(original==HiZCandidateKey{original.fingerprint,800,600}),
           "Resizing reused old candidate margins");
}

int main() {
    try {
        check_candidates();
        const auto mips=hiz_mip_sizes(1919,1079);
        expect(mips.size()==11 && mips.front().width==960 &&
               mips.front().height==540 &&
               mips.back().width==1&&mips.back().height==1,
               "Odd-extent chain wrong");
        expect(hiz_mip_sizes(1,1).size()==1,"Single pixel chain missing");
        expect(hiz_mip_sizes(1,2048).back().height==1,
               "Non-square chain wrong");
        bool threw=false;
        try{(void)hiz_mip_sizes(0,400);}catch(std::invalid_argument const&){threw=true;}
        expect(threw,"Zero-sized extent accepted");
        expect(std::abs(hiz_reduce_2x2(.1f,.8f,.4f,.6f,false)-.8f)<.0001f,
               "Normal-Z max reduction failed");
        expect(std::abs(hiz_reduce_2x2(.1f,.8f,.4f,.6f,true)-.1f)<.0001f,
               "Reversed-Z min reduction failed");
        expect(hiz_reduce_2x2(NAN,.8f,.4f,.6f,false)==1.f,
               "Unknown depth must fail open");
        RenderGraph graph;
        auto depth=graph.add_resource("frame opaque depth",true,
                                     ResourceAccess::DepthWrite);
        auto plan=append_hiz_graph(graph,depth,7,5);
        expect(plan.mips.size()==3&&plan.passes.size()==3,"Wrong mip plan");
        const auto ordered=graph.compile();
        expect(ordered.passes.size()==3,"Hi-Z passes omitted");
        expect(ordered.passes[0].transitions.size()>=2,
               "Depth shader-read and mip storage-write transitions missing");
        expect(!ordered.passes[1].barriers.empty(),
               "Reduction hazard barrier missing");
        HiZTemporalHistory history;
        history.begin_frame(640,480,1,true);
        expect(!history.eligible_for_occlusion(),"Camera cut reused invalid depth");
        history.published();
        expect(!history.eligible_for_occlusion(),"One frame prematurely enabled Hi-Z");
        history.published();
        expect(history.eligible_for_occlusion(),"Stable history never eligible");
        history.begin_frame(640,480,1,false);
        expect(history.eligible_for_occlusion(),"Stable camera reset history");
        history.begin_frame(800,600,1,false);
        expect(!history.eligible_for_occlusion(),"Resize retained old depth");
        history.published();history.published();
        history.begin_frame(800,600,2,false);
        expect(!history.eligible_for_occlusion(),"Scene generation reused old depth");
        std::puts("PASS Hi-Z mip reduction / typed graph / temporal invalidation");
        return 0;
    } catch(std::exception const& e) {
        std::fprintf(stderr,"Hi-Z graph validation failed: %s\n",e.what());
        return 1;
    }
}
