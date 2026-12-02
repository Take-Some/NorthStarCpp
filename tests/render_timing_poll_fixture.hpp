#pragma once

#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_material_timing_api.h>
#include <northstarcpp/render_timing_api.h>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>

// Polling the general timing API alone must publish the first submitted
// frame; no subsequent draw, capture or resident-timing callback may be
// required to make progress.
inline void render_frame_timing_poll_fixture(
    NorthStarRenderApi const& render, NorthStarRenderTimingApi const& timing,
    void* renderer, NorthStarRenderFrame frame)
{
    frame.verify_pixels=0;
    if(!render.draw(renderer,&frame))
        throw std::runtime_error("Initial asynchronous timing draw failed");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    NorthStarRenderTimingStats sample{};
    do {
        timing.read(renderer,&sample);
        if(sample.valid)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(std::chrono::steady_clock::now()<deadline);
    if(!sample.valid || !sample.gpu_timestamp_frequency_hz ||
       !std::isfinite(sample.total_gpu_ms) || sample.total_gpu_ms<0.)
        throw std::runtime_error("General timing poll did not complete the first GPU frame");
}

// Real provider regression: completed query values and draw metadata must
// survive pool reuse together, and an empty frame must retire the old report.
inline void render_timing_poll_fixture(
    NorthStarRenderApi const& render, NorthStarRenderMaterialsApi const& materials,
    NorthStarRenderMaterialTimingApi const& timing, void* renderer,
    NorthStarRenderFrame frame)
{
    auto require=[](bool value,char const* message) {
        if(!value)throw std::runtime_error(message);
    };
    NorthStarMaterialVertex vertices[]{
        {-1.f,-1.f,4.f,0.f,0.f,-1.f,0.f,1.f},
        { 1.f,-1.f,4.f,0.f,0.f,-1.f,1.f,1.f},
        { 0.f, 1.f,4.f,0.f,0.f,-1.f,.5f,0.f},
        {-1.f,-1.f,5.f,0.f,0.f,-1.f,0.f,1.f},
        { 1.f,-1.f,5.f,0.f,0.f,-1.f,1.f,1.f},
        { 0.f, 1.f,5.f,0.f,0.f,-1.f,.5f,0.f}
    };
    NorthStarMaterialBatch batches[2]{};
    for(unsigned i=0;i<2;++i) {
        auto& batch=batches[i];
        batch.vertices=vertices+3u*i;
        batch.vertex_count=3;
        batch.base_color[i]=1.f;
        batch.base_color[3]=1.f;
        batch.roughness=1.f;
        batch.unlit=1;
    }
    auto valid_shape=[](NorthStarMaterialTimingReport const& report,
                        unsigned count,unsigned vertices_per_batch) {
        if(!report.valid || report.struct_size!=sizeof(report) ||
           report.scope_count!=count || !report.timestamp_frequency_hz)return false;
        for(unsigned i=0;i<count;++i) {
            const auto& sample=report.scopes[i];
            if(!sample.valid || sample.batch_index!=i || sample.vertex_count!=vertices_per_batch ||
               !std::isfinite(sample.gpu_ms) || sample.gpu_ms<0.)return false;
        }
        return true;
    };
    require(materials.set_batches(renderer,batches,2),"Timing fixture materials rejected");
    frame.verify_pixels=1; // the existing pixel path provides a completed GPU frame
    require(render.draw(renderer,&frame),"Timing fixture GPU draw failed");
    NorthStarMaterialTimingReport complete{},repeated{};
    complete.struct_size=sizeof(complete);
    repeated.struct_size=sizeof(repeated);
    require(timing.read(renderer,&complete) && valid_shape(complete,2,3),
            "Completed material timing metadata is missing");
    require(timing.read(renderer,&repeated) && valid_shape(repeated,2,3),
            "Repeated completed timing poll lost the snapshot");
    for(unsigned i=0;i<2;++i)
        require(complete.scopes[i].gpu_ms==repeated.scopes[i].gpu_ms,
                "Repeated timing poll changed a completed sample");

    batches[0].vertex_count=6;
    require(materials.set_batches(renderer,batches,1),"Timing fixture update rejected");
    frame.verify_pixels=0;
    require(render.draw(renderer,&frame),"Asynchronous timing fixture draw failed");
    NorthStarMaterialTimingReport polled{};
    polled.struct_size=sizeof(polled);
    require(timing.read(renderer,&polled),"Timing poll lost the last completed report");
    require(valid_shape(polled,2,3) || valid_shape(polled,1,6),
            "Timing values and material metadata came from different submissions");
    frame.verify_pixels=1;
    require(render.draw(renderer,&frame),"Timing fixture completion draw failed");
    require(timing.read(renderer,&polled) && valid_shape(polled,1,6),
            "Timing snapshot did not advance to the new material layout");

    require(materials.set_batches(renderer,nullptr,0),"Timing fixture cleanup rejected");
    require(render.draw(renderer,&frame),"Empty material timing frame failed");
    timing.read(renderer,&polled);
    require(!polled.valid && !polled.scope_count &&
            polled.struct_size==sizeof(polled),
            "Empty material frame leaked a stale timing report");
}
