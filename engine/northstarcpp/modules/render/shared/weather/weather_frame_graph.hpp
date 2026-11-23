#pragma once
// NorthStarCpp weather compute/pass ordering contract. This is a compiled
// provider-neutral GPU dependency plan; each provider must bind concrete GPU
// images/buffers and record real dispatch/draws before enabling production.
#include "../graph/render_graph.hpp"

namespace northstarcpp::render {
struct WeatherFrameGraphResources {
    ResourceId depth,gbuffer,particles,weather_cells,cloud_shadow,
        fog_froxels,fog_history,hdr,output;
};
struct WeatherFrameGraph {
    RenderGraph graph{};
    WeatherFrameGraphResources resources{};
};
inline WeatherFrameGraph make_weather_frame_graph() {
    WeatherFrameGraph frame{};
    auto& g=frame.graph;
    using A=ResourceAccess;
    using K=ResourceKind;
    auto& r=frame.resources;
    r.depth=g.add_resource("opaque depth");
    r.gbuffer=g.add_resource("GBuffer scene");
    r.particles=g.add_resource("GPU particles",true,A::StorageRead,K::Buffer);
    r.weather_cells=g.add_resource("weather surface cells",true,A::ShaderRead,K::Buffer);
    r.cloud_shadow=g.add_resource("world cloud shadow");
    r.fog_froxels=g.add_resource("volumetric froxel lighting");
    r.fog_history=g.add_resource("temporal froxel history",true,A::StorageRead);
    r.hdr=g.add_resource("HDR scene");
    r.output=g.add_resource("swapchain",true,A::Present);
    auto opaque=g.add_pass({"opaque depth/GBuffer",{}, {r.depth,r.gbuffer},{},
        {{r.depth,A::DepthWrite},{r.gbuffer,A::ColorAttachment}}});
    auto simulate=g.add_pass({"weather GPU particle integration",
        {r.particles},{r.particles},{opaque},
        {{r.particles,A::StorageWrite}}});
    auto collide=g.add_pass({"weather GPU particle depth collision",
        {r.depth,r.particles},{r.particles},{simulate},
        {{r.depth,A::ShaderRead},{r.particles,A::StorageWrite}}});
    auto clouds=g.add_pass({"world cloud shadow compute",
        {r.depth},{r.cloud_shadow},{opaque},
        {{r.depth,A::ShaderRead},{r.cloud_shadow,A::StorageWrite}}});
    auto fog=g.add_pass({"volumetric froxel light integration",
        {r.cloud_shadow,r.depth},{r.fog_froxels},{clouds},
        {{r.cloud_shadow,A::ShaderRead},{r.depth,A::ShaderRead},
         {r.fog_froxels,A::StorageWrite}}});
    auto history=g.add_pass({"temporal froxel resolve",
        {r.fog_froxels,r.fog_history},{r.fog_history},{fog},
        {{r.fog_froxels,A::ShaderRead},{r.fog_history,A::StorageWrite}}});
    auto deferred=g.add_pass({"deferred wet snow PBR",
        {r.gbuffer,r.depth,r.weather_cells,r.cloud_shadow,r.fog_history},
        {r.hdr},{history},
        {{r.gbuffer,A::ShaderRead},{r.depth,A::ShaderRead},
         {r.weather_cells,A::StorageRead},
         {r.cloud_shadow,A::ShaderRead},{r.fog_history,A::ShaderRead},
         {r.hdr,A::ColorAttachment}}});
    auto particles=g.add_pass({"forward weather translucency",
        {r.particles,r.depth,r.hdr},{r.hdr},{collide,deferred},
        {{r.particles,A::StorageRead},{r.depth,A::DepthRead},
         {r.hdr,A::ColorAttachment}}});
    g.add_pass({"composite/present",{r.hdr,r.output},{r.output},{particles},
        {{r.hdr,A::ShaderRead},{r.output,A::ColorAttachment}}});
    return frame;
}
} // namespace northstarcpp::render
