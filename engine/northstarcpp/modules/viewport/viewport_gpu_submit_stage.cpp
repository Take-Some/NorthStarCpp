#include "viewport_internal.hpp"
#include "viewport_gpu_submit_stage.hpp"
namespace northstarcpp {
void Viewport::submit_scene_gpu_streams(FrameContext& input) {
        if(state->pick_v2_api) {
            if(!viewport_detail::submit_pick_streams(state->renderer,
                state->pick_v2_api,input.collect_pick,input.pick_complete,
                state->frame_scratch.pick_triangles,state->frame_scratch.pick_cube_entities))
                throw state->module->error("Cannot submit entity ID picking streams");
            state->pick_scene_complete=input.collect_pick && input.pick_complete;
        }
        if(state->lights_api) {
            if(!state->lights_api->set_lights(state->renderer,
                input.lights.empty()?nullptr:input.lights.data(),
                static_cast<std::uint32_t>(input.lights.size())))
                throw state->module->error("Cannot submit dynamic scene lights");
        } else if(!input.lights.empty()&&!state->warned_missing_light_provider) {
            northstarcpp::diagnostics::console::logf("[WARN] [engine.render] %zu scene lights ignored: "
                "render provider lacks optional dynamic-light ABI\n",input.lights.size());
            state->warned_missing_light_provider=true;
        }
        if(state->surface_api && state->world_surfaces_ready) {
            input.surface_ids.resize(state->cubes.size(),0u); // debug/HLOD/gizmo neutral
            if(!state->surface_api->set_cube_surfaces(state->renderer,
                input.surface_ids.data(),static_cast<std::uint32_t>(input.surface_ids.size())))
                throw state->module->error("Cannot submit world surface selectors");
        }
        if(state->triangle_api &&
           !state->triangle_api->set_triangles(state->renderer,
               state->mesh_vertices.empty()?nullptr:state->mesh_vertices.data(),
               static_cast<std::uint32_t>(state->mesh_vertices.size())))
            throw state->module->error("Cannot submit scene mesh triangles");
}
bool Viewport::submit_gpu_frame(FrameContext& frame_context) {
    auto* counters=diagnostics::frame_memory::counters;
    const auto* memory_api=counters?state->module->query_extension<NorthStarRenderFrameMemoryApi>(
        NORTHSTARCPP_RENDER_FRAME_MEMORY_MODULE_ABI):nullptr;
    const diagnostics::frame_memory::Scope memory_scope(counters,memory_api);
    submit_scene_gpu_streams(frame_context);
        if(state->skinned_material_api &&
           !state->skinned_material_api->set_batches(state->renderer,
               frame_context.skin_batches.empty()?nullptr:frame_context.skin_batches.data(),
               static_cast<std::uint32_t>(frame_context.skin_batches.size())))
            throw state->module->error("Cannot upload native GPU skin batches");
        using MaterialStatus=viewport_detail::MaterialSubmitStatus;
        switch(viewport_detail::submit_material_streams(state->renderer,
            state->material_api,state->material_api_v2,
            state->shader_reload_api,state->shader_reload_v2,
            frame_context.requires_material_v2,state->frame_scratch.gpu_materials,state->frame_scratch.gpu_materials_v2,state->frame_scratch.material_keys)) {
        case MaterialStatus::ok:
            break;
        case MaterialStatus::missing_graph_provider:
            throw std::runtime_error("Render provider has no Material Graph/Instance ABI v2");
        case MaterialStatus::graph_upload_failed:
            throw state->module->error("Cannot upload authored Material Graph batches");
        case MaterialStatus::material_upload_failed:
            throw state->module->error("Cannot upload authored GPU materials");
        case MaterialStatus::shader_references_failed:
            throw state->module->error("Cannot bind material keys for shader reload");
        }
        if(state->foliage_api && state->rigid_api) {
            if(state->foliage_motion_scratch.size()!=state->rigid_draw_scratch.size())
                throw std::runtime_error("Foliage motion stream lost rigid instance alignment");
            if(!state->foliage_api->set_frame(state->renderer,&state->foliage_frame,
                state->foliage_motion_scratch.empty()?nullptr:state->foliage_motion_scratch.data(),
                static_cast<std::uint32_t>(state->foliage_motion_scratch.size())))
                throw state->module->error("Cannot submit foliage motion frame");
        }
        const bool has_gpu_material_layers=std::any_of(
            state->rigid_material_sources.begin(),state->rigid_material_sources.end(),
            [](MaterialDefinition const* material) {
                return material && !material->gpu_layers.empty();
            });
        if(state->rigid_api && state->rigid_layers_api &&
           !state->rigid_layer_backend_failed && has_gpu_material_layers) {
            if(!viewport_detail::submit_gpu_material_layers(
                state->renderer,state->rigid_layers_api,
                state->rigid_draw_scratch,state->rigid_material_sources,
                state->rigid_layer_stack_scratch,
                state->rigid_layer_scratch,
                state->rigid_layer_overrides,
                state->rigid_layer_override_scratch)) {
                // A GPU allocation failure must not abort the Editor or
                // Player. The loader retained the legacy baked PBR maps.
                // Retry the original render ABI once, not every frame.
                state->rigid_layer_backend_failed=true;
                std::fprintf(stderr,
                    "[WARN] [engine.render] Native GPU multilayer upload "
                    "failed: switching this viewport to baked PBR. %s\n",
                    state->module->error("Multilayer backend unavailable").what());
                if(!state->rigid_api->set_instances(state->renderer,
                    state->rigid_draw_scratch.empty()?nullptr:state->rigid_draw_scratch.data(),
                    static_cast<std::uint32_t>(state->rigid_draw_scratch.size())))
                    throw state->module->error(
                        "Native layer upload and baked PBR fallback both failed");
            }
        } else if(state->rigid_api &&
           !state->rigid_api->set_instances(state->renderer,
               state->rigid_draw_scratch.empty()?nullptr:state->rigid_draw_scratch.data(),
               static_cast<std::uint32_t>(state->rigid_draw_scratch.size())))
            throw state->module->error("Cannot submit GPU rigid instances");
        state->prepare_ui_overlay(frame_context.gameplay_overlay || !state->ui_document.nodes.empty());
        return state->api->draw(state->renderer,&frame_context.frame)!=0;
}
} // namespace northstarcpp
