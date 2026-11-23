#include "viewport_internal.hpp"
#include "../shared/frame_profiler.hpp"
#include "../shared/console_diagnostics.hpp"
#include <northstarcpp/task_scheduler.hpp>
#include <future>
#include <thread>
namespace northstarcpp {
void Viewport::prepare_animation_frame(Scene const& scene,bool first_person_visual) {
    auto& skeletal_frame=state->skeletal_frame;
    auto& frame_index=state->frame_builder;
    // Editor and Player share this render path. Only the read-only Scene
    // snapshot is shared: skeletal_frame and frame_index have distinct
    // outputs. Render/GPU, Jolt, ECS and V8 remain on their owner threads.
    // A bounded frame lane avoids creating a thread for every draw. With
    // small scenes or busy worker queues, use the original serial path.
    std::future<void> skeletal_job;
    const auto* parallelOpt=std::getenv("NORTHSTARCPP_PARALLEL_FRAME_PREP");
    const bool try_parallel=scene.components.size()>=1024u &&
        scene.objects.size()>=512u &&
        std::thread::hardware_concurrency()>=4u &&
        !diagnostics::frame_memory::counters &&
        (!parallelOpt || parallelOpt[0]!='0');
    if(try_parallel) {
        try {
            auto& lane=task_scheduler::frame_preparation_tasks();
            if(lane.pending()<4u) {
                skeletal_job=lane.submit(task_scheduler::Priority::high,{},
                    [&skeletal_frame,&scene] {skeletal_frame.prepare(scene);});
            }
        } catch(std::runtime_error const&) {
            // Graceful backpressure. A saturated executor must never drop
            // render work or turn frame preparation into a hard failure.
        }
    }
    try {
        frame_index.prepare(scene,state->world_surfaces_ready,first_person_visual);
    } catch(...) {
        // A future from a packaged task does not wait in its destructor.
        // Explicitly join before scene/state references can be unwound.
        if(skeletal_job.valid())skeletal_job.wait();
        throw;
    }
    diagnostics::FrameProfileScope::measure_current(
        diagnostics::FrameStage::animation,[&] {
            if(skeletal_job.valid())skeletal_job.get();
            else skeletal_frame.prepare(scene);
        });
    // Animation overrides must apply only after the worker has joined.
    if(skeletal_frame.has_cycles)
        northstarcpp::diagnostics::console::logf(
            "[WARN] [engine.scene] Cyclic bone attachment ignored\n");
    for(auto const& [entity_id,override]:state->script_animation_overrides) {
        if(override.clip_reference.empty())continue;
        skeletal_frame.animations[entity_id]=override.clip_reference;
        skeletal_frame.graphs.erase(entity_id);
    }
    // Runtime graphs override authored and scripted direct YCD clips only
    // for entities that explicitly opt in. Frame snapshots are populated
    // after the skeletal preparation worker completes.
    for(auto const& [entity_id,ref]:state->script_graph_overrides) {
        if(ref.empty())continue;
        skeletal_frame.graphs[entity_id]=ref;
        skeletal_frame.animations.erase(entity_id);
    }
    for(auto const& [entity_id,parameters]:state->script_graph_parameters)
        if(skeletal_frame.graphs.count(entity_id))
            for(auto const& [name,value]:parameters)
                skeletal_frame.graph_parameters[entity_id].emplace_back(name,value);
}
} // namespace northstarcpp
