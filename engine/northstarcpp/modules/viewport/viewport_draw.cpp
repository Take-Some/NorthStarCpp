#include "viewport_internal.hpp"
#include "viewport_visibility_stage.hpp"
#include "viewport_lighting_stage.hpp"
#include "viewport_gpu_submit_stage.hpp"
#include "viewport_geometry_stage.hpp"
#include "../render/shared/weather/foliage_wind.hpp"
#include <northstarcpp/sky_lightning_bolt.hpp>
#include "viewport_foot_contact_timeline.hpp"
#include "viewport_native_clip_phase.hpp"
#include <atomic>
#include "../shared/console_diagnostics.hpp"
#include "viewport_weapon_fx_lights.hpp"
#include "viewport_weapon_fx_projected.hpp"
#include "viewport_sand_footprints.hpp"
#include "../render/shared/occlusion/visibility_pass.hpp"
#include "viewport_native_visibility.hpp"
#include <cstring>
#include <cstdlib>
#include <northstarcpp/camera_owner_clearance.hpp>
#include <northstarcpp/player_camera_rig.hpp>
#include <northstarcpp/task_scheduler.hpp>
#include <future>
#include <thread>

#include "viewport_terrain_splat.hpp"
#include "viewport_hlod_fallback.hpp"

namespace northstarcpp {
#include "viewport_endorphin_bindings.inc"
#include "viewport_endorphin_recovery.inc"
// Optional per-entity authoring component uses one of the native YTD
// albedo entry names. Unspecified map proxies derive their surface from
// existing scene layer/actor names without changing collision or transforms.
static std::uint32_t world_surface_category(std::string name) {
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if(name=="rock_moss" || name.find("rock")!=std::string::npos ||
       name.find("cliff")!=std::string::npos ||
       name.find("perimeter")!=std::string::npos)return 2;
    if(name=="terrain_forest_floor" ||
       name.find("forest")!=std::string::npos ||
       name.find("grass")!=std::string::npos)return 3;
    if(name=="ground_sand" || name.find("sand")!=std::string::npos ||
       name.find("terrain")!=std::string::npos ||
       name.find("ground")!=std::string::npos ||
       name.find("deck")!=std::string::npos ||
       name.find("platform")!=std::string::npos)return 1;
    return 0;
}

void Viewport::draw(Scene const& scene, int selected, bool verify_pixels, PhysicsScene const* physics,
                    FpsArena const* fps, bool paused, CameraPose const* camera_pose,
                    SceneWorld const* scene_world, bool show_fps_overlay,
                    bool show_streaming_debug, ViewportGizmo const* gizmo,
                    FpsWeaponEffects const* weapon_fx,
                    std::map<world::ChunkKey,world::TerrainChunk> const* terrain_chunks,
                    std::string const& terrain_material,
                    std::array<std::string,4> const& terrain_material_layers)
{
    state->authored_appearance.reconcile(scene, *state->appearance_registry,
        [&](std::uint64_t id, std::exception const& error) {
            state->warn_asset("Appearance scene component", std::to_string(id), error);
        });
    auto const appearance_snapshot = state->appearance_registry->active_paths_snapshot();
    auto const& appearance_paths = *appearance_snapshot;
    // Scratch is reset before the host issues any new provider upload.
    // Its allocations are retained for the next frame, never shared across Viewports.
    state->frame_scratch.begin_frame();
    static const bool qa_render_breakdown=std::getenv(
        "NORTHSTARCPP_QA_RENDER_BREAKDOWN")!=nullptr;
    using RenderClock=std::chrono::steady_clock;
    const auto qa_r0=qa_render_breakdown?RenderClock::now():RenderClock::time_point{};
    // Actor-local render identity is invariant for this draw. Querying
    // scene_pawn::is_local inside the per-object loop scanned the entire
    // component array repeatedly (quadratic in dense City scenes).
    // Resolve once, including pawn validity and controller precedence.
    const auto localPawnIndex=scene_pawn::local_index(scene);
    const std::uint64_t localPawnId=localPawnIndex?
        scene.objects[*localPawnIndex].node.id:0u;
    const auto localPawn=[localPawnId](SceneObject const& object) noexcept {
        return localPawnId!=0u && object.node.id==localPawnId;
    };
    // Preload MT28 original meshes and their YMAT/YTD dependencies on the
    // single background decoder, before submitting visible objects.
    if(state->native_model_preloader && !state->vehicle_models_prewarm_queued) {
        std::size_t scheduled=0;
        for(auto const& obj:scene.objects) {
            auto const& ref=obj.node.asset;
            if(ref.find("mahir_mt28")==std::string::npos ||
               !viewport_detail::safe_native_preload_reference(
                   ref,state->source_project_root))continue;
            if(state->native_model_preloader->enqueue(ref,true))++scheduled;
            if(scheduled>=32u)break;
        }
        if(scheduled)state->vehicle_models_prewarm_queued=true;
    }
    // One animation clock per Viewport; paused scenes freeze their pose.
    auto const now=std::chrono::steady_clock::now();
    float delta=0.f;
    if(state->last_native_frame!=std::chrono::steady_clock::time_point{})
        delta=std::clamp(std::chrono::duration<float>(
            now-state->last_native_frame).count(),0.f,0.1f);
    state->last_native_frame=now;
    if(paused)delta=0.f;
    auto& skeletal_frame=state->skeletal_frame;
    auto& frame_index=state->frame_builder;
    const bool runtime_camera=camera_pose && !gizmo && (selected==-2 || fps);
    const bool first_person_visual=camera_pose && !gizmo &&
        (!camera_pose->director_mode ||
         *camera_pose->director_mode==CameraMode::first_person);
    RECT client{};
    const float camera_aspect=first_person_visual &&
        GetClientRect(state->window_handle,&client) && client.bottom>client.top?
        float(client.right-client.left)/float(client.bottom-client.top):1.f;
    const bool trace_ads=std::getenv("NORTHSTARCPP_TRACE_ADS_VISIBILITY")!=nullptr;
    const bool qa_weapon_frames=std::getenv("NORTHSTARCPP_QA_WEAPON_FRAMES")!=nullptr;
    // Process-level trace flag; never query the CRT once per scene object.
    static const bool trace_armament=std::getenv("NORTHSTARCPP_TRACE_ARMAMENT")!=nullptr;

    prepare_animation_frame(scene,first_person_visual);
    auto const& animation_bindings=skeletal_frame.animations;
    auto const& graph_bindings=skeletal_frame.graphs;
    // Explicit, per-entity opt-in. No global flag or model-name heuristic.
    std::unordered_set<std::uint64_t> advanced_deformation_entities;
    std::unordered_set<std::uint64_t> authored_hair_entities;
    for(auto const& c:scene.components) {
        if(c.type=="northstar.character.deformation" && c.version==1 &&
           c.payload=="anatomical_corrective.v1")
            advanced_deformation_entities.insert(c.entity_id);
        // hair.v1 is an authored two-column card groom with roots at minimum
        // UV V. Its detailed dynamics belong to this actor, including NPCs.
        if(c.type=="northstar.character.secondary_motion" && c.version==1 &&
           c.payload=="hair.v1")
            authored_hair_entities.insert(c.entity_id);
    }

    std::optional<CameraPose> owner_safe_camera;
    // CameraDirector has already resolved owner clearance for its final pose.
    // Only legacy cameras submitted without a director need a viewport fallback.
    if(runtime_camera && !camera_pose->director_mode) {
        if(auto const local=localPawnIndex) {
            auto const& owner=scene.objects[*local];
            bool full_body_view=false;
            for(auto const& visual:scene.objects) {
                if(visual.node.id!=owner.node.id &&
                   visual.node.parent!=owner.node.id)continue;
                if(auto const* mode=frame_index.first_person(visual.node.id))
                    full_body_view|=mode->full_body;
            }
            const auto eye_height=gameplay::camera_rig(
                scene,owner.node.id).eye_height;
            const auto offset_x=camera_pose->position.x-owner.position.x;
            const auto offset_z=camera_pose->position.z-owner.position.z;
            const auto facing_depth=offset_x*std::sin(camera_pose->yaw)+
                offset_z*std::cos(camera_pose->yaw);
            // A saved first-person visual mode must not force an orbiting
            // third-person camera through the face when the boom contracts.
            const bool camera_at_authored_eye=
                std::abs(camera_pose->position.y-
                    (owner.position.y+eye_height))<.14f &&
                offset_x*offset_x+offset_z*offset_z<.025f;
            const bool first_person_eye=(full_body_view || fps ||
                camera_at_authored_eye) &&
                facing_depth>=-.08f &&
                offset_x*offset_x+offset_z*offset_z<.12f;
            const auto radius=first_person_eye?
                camera_collision::first_person_head_radius:
                (camera_pose->position.y>
                    owner.position.y+eye_height-.27f?.54f:.77f);
            const auto corrected=camera_collision::keep_camera_outside_player(
                camera_pose->position,owner.position,eye_height,
                camera_pose->yaw,radius,first_person_eye,
                [&](Vector3 const& candidate) {
                    if(!physics)return true;
                    const Vector3 pivot{owner.position.x,
                        owner.position.y+eye_height,owner.position.z};
                    const auto hit=physics->sweep_sphere(
                        pivot,candidate,.12f,*local);
                    return !hit || hit->fraction>=.999f;
                });
            if(camera_collision::player_camera_distance_squared(
                corrected,camera_pose->position)>1.e-8f) {
                owner_safe_camera=*camera_pose;
                owner_safe_camera->position=corrected;
                camera_pose=&*owner_safe_camera;
            }
        }
    }

    // The local first-person skin and its attachments share a short render near plane.
    if(runtime_camera && first_person_visual) {
        if(auto const local=localPawnIndex) {
            auto const owner_id=scene.objects[*local].node.id;
            bool has_local_viewmodel=false;
            for(auto const& visual:scene.objects) {
                if(visual.node.visible &&
                   (visual.node.id==owner_id || visual.node.parent==owner_id) &&
                   frame_index.first_person(visual.node.id)) {
                    has_local_viewmodel=true;
                    break;
                }
            }
            if(has_local_viewmodel) {
                if(!owner_safe_camera)owner_safe_camera=*camera_pose;
                owner_safe_camera->near_plane=
                    camera_collision::viewmodel_near_plane(camera_pose->near_plane);
                camera_pose=&*owner_safe_camera;
            }
        }
    }
    static const bool qa_camera=std::getenv("NORTHSTARCPP_QA_CAMERA")!=nullptr;
    if((trace_armament || qa_camera) && camera_pose) {
        static unsigned camera_frames=0;
        if(camera_frames++<18u || camera_frames%40u==0u)
            northstarcpp::diagnostics::console::logf(
                "[INFO] [engine.viewport] final_render_eye"
                " pos=(%.3f,%.3f,%.3f) adjusted=%u"
                " fov=%.1f near=%.3f yaw=%.6f pitch=%.6f"
                " pawn=%llu view_target=%llu mode=%u\n",
                camera_pose->position.x,camera_pose->position.y,
                camera_pose->position.z,unsigned(bool(owner_safe_camera)),
                camera_pose->fov_y_degrees,camera_pose->near_plane,
                camera_pose->yaw,camera_pose->pitch,
                static_cast<unsigned long long>(physics?physics->controlled_entity():0),
                static_cast<unsigned long long>(physics?physics->view_target():0),
                camera_pose->director_mode?unsigned(*camera_pose->director_mode):unsigned(-1));
    }
    for(auto it=state->native_playback.begin();
        it!=state->native_playback.end();) {
        if(!frame_index.is_active(it->first))
            it=state->native_playback.erase(it);
        else ++it;
    }
    for(auto it=state->native_playback.begin();
        it!=state->native_playback.end();) {
        if(!animation_bindings.count(it->first) &&
           !graph_bindings.count(it->first) &&
           !skeletal_frame.procedural_humanoids.count(it->first))
            it=state->native_playback.erase(it);
        else ++it;
    }
    state->asset_stats={};
    state->preview_frame_hits=0;
    state->preview_frame_vertices=0;
    // A camera/scene redraw makes old GPU picking snapshots obsolete.
    // Invalidate logically; provider keeps in-flight resources until its fence.
    ++state->pick_generation;
    if(state->pick_async_api &&
       !state->pick_async_api->invalidate_before(
           state->renderer,state->pick_generation))
        throw state->module->error("Cannot invalidate stale GPU pick requests");
    state->pick_entity_actor.clear();
    state->pick_scene_complete=false;
    auto& cubes = state->cubes;
    cubes.clear();
    state->cube_actor_map.clear();
    auto& surface_ids = state->surface_ids;
    surface_ids.clear();
    auto& mesh_vertices=state->mesh_vertices;
    mesh_vertices.clear();
    bool const collect_pick=state->pick_v2_api && gizmo && camera_pose && !fps;
    bool pick_complete=true;
    auto& pick_triangles=state->frame_scratch.pick_triangles;
    auto& pick_cube_entities=state->frame_scratch.pick_cube_entities;
    std::uint64_t current_pick_entity=0;
    auto add_pick=[&](Vector3 const& position) {
        if(!collect_pick || !current_pick_entity || !pick_complete)return;
        if(pick_triangles.size()>=180000u) {pick_complete=false;return;}
        pick_triangles.push_back({position.x,position.y,position.z,0,
                                  current_pick_entity});
    };
    // Native drawable sections carry their own YMAT references; they must
    // be rendered through UV/PBR batches even without an authored override.
    // Skip the scene-wide native-extension probe when the provider already
    // exposes the material ABI. In large benchmark scenes this otherwise
    // performs thousands of redundant checks on every rendered frame.
    if(!state->material_api && !state->material_api_v2) {
        bool has_native_materials=false;
        if(state->project_assets && !frame_index.has_materials())
            for(auto const& object:scene.objects) {
                auto const& asset=object.node.asset;
                auto const end=asset.find('@');
                if(end>=4u &&
                   (asset.compare(end-4u,4u,".ydd")==0 ||
                    asset.compare(end-4u,4u,".ydr")==0)) {
                    has_native_materials=true;
                    break;
                }
            }
        if(frame_index.has_materials() || has_native_materials) {
            if(state->module->provider()=="d3d12") {
                // D3D12 retains its native skydome/HUD path for scenes without
                // authored PBR assets. Until its optional material extension
                // is present, use D3D11 rather than drawing UV-less proxies.
                state->fallback_to_d3d11();
                if(state->retained_sky) {
                    auto original_sky=*state->retained_sky;
                    set_sky(original_sky);
                }
            }
            if(!state->material_api && !state->material_api_v2)
                throw std::runtime_error(
                    "Active engine.render provider lacks native UV/PBR materials ABI");
        }
    }
    auto& skin_batches=state->skin_batches;
    skin_batches.begin_frame();
    auto const* resident_api=state->module->query_extension<NorthStarRenderDeformationApi>(
        NORTHSTARCPP_RENDER_DEFORMATION_MODULE_ABI);
    if(resident_api && (resident_api->abi_version!=NORTHSTARCPP_RENDER_DEFORMATION_ABI ||
        resident_api->struct_size<sizeof(NorthStarRenderDeformationApi) ||
        !resident_api->begin_frame || !resident_api->has_mesh ||
        !resident_api->register_mesh || !resident_api->submit_pose ||
        !resident_api->stats))resident_api=nullptr;
    if(resident_api && !resident_api->begin_frame(state->renderer))resident_api=nullptr;
    if(state->resident_backend_failed)resident_api=nullptr;
    auto const* resident_skin_api=resident_api?state->module->query_extension<NorthStarRenderResidentSkinApi>(
        NORTHSTARCPP_RENDER_RESIDENT_SKIN_MODULE_ABI):nullptr;
    if(resident_skin_api&&(resident_skin_api->abi_version!=NORTHSTARCPP_RENDER_RESIDENT_SKIN_ABI||
        resident_skin_api->struct_size<sizeof(NorthStarRenderResidentSkinApi)||!resident_skin_api->register_mesh))
        resident_skin_api=nullptr;
    if(std::getenv("NORTHSTARCPP_DISABLE_RESIDENT_SKIN"))resident_skin_api=nullptr;
    // Experimental cloth is deliberately not the default. In particular,
    // the CPU collision path for focused/possessed actors is preserved.
    const bool qa_cloth_fixed_dt=std::getenv("NORTHSTARCPP_QA_CLOTH_FIXED_DT")!=nullptr;
    auto const* gpu_cloth_api=resident_skin_api?state->module->query_extension<NorthStarRenderGpuClothApi>(
        NORTHSTARCPP_RENDER_GPU_CLOTH_MODULE_ABI):nullptr;
    auto const* cloth_contact_api=gpu_cloth_api?state->module->query_extension<NorthStarRenderClothContactApi>(
        NORTHSTARCPP_RENDER_CLOTH_CONTACT_MODULE_ABI):nullptr;


    auto& rigid_draws=state->rigid_draw_scratch;
    rigid_draws.clear();
    state->rigid_material_sources.clear();
    state->foliage_motion_scratch.clear();
    state->foliage_frame={};
    state->foliage_frame.delta_seconds=delta;
    state->foliage_frame.simulation_seconds=static_cast<float>(state->world_wind.seconds);
    if(localPawnIndex && !gizmo) {
        auto const& pawn=scene.objects[*localPawnIndex];
        state->foliage_frame.pawn_entity_id=pawn.node.id;
        state->foliage_frame.foot[0]=pawn.position.x;
        state->foliage_frame.foot[1]=pawn.position.y; // authoritative scene pawn origin
        state->foliage_frame.foot[2]=pawn.position.z;
        state->foliage_frame.contact_enabled=1u;
    }
    auto material_vertices=[&](std::string const& ref)
        ->std::vector<NorthStarMaterialVertex>& {
        return state->frame_scratch.material_vertices(ref);
    };
    auto transformed=[&](Vector3 v,NorthStarRenderCube const& cube,
                         Vector3 const& origin) {
        return Vector3{
            origin.x+cube.rotation[0]*v.x+cube.rotation[1]*v.y+cube.rotation[2]*v.z,
            origin.y+cube.rotation[3]*v.x+cube.rotation[4]*v.y+cube.rotation[5]*v.z,
            origin.z+cube.rotation[6]*v.x+cube.rotation[7]*v.y+cube.rotation[8]*v.z};
    };
    auto normal_direction=[&](Vector3 v,NorthStarRenderCube const& c) {
        Vector3 n{c.rotation[0]*v.x+c.rotation[1]*v.y+c.rotation[2]*v.z,
                  c.rotation[3]*v.x+c.rotation[4]*v.y+c.rotation[5]*v.z,
                  c.rotation[6]*v.x+c.rotation[7]*v.y+c.rotation[8]*v.z};
        auto const len=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
        return len>1.e-6f?Vector3{n.x/len,n.y/len,n.z/len}:
              Vector3{0.f,1.f,0.f};
    };
    auto push_material=[&](std::vector<NorthStarMaterialVertex>& dst,
                           Vector3 position,Vector3 normal,float u,float v) {
        if(dst.size()>=NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES)
            throw std::runtime_error("Material mesh vertex limit exceeded");
        dst.push_back({position.x,position.y,position.z,
                       normal.x,normal.y,normal.z,u,v});
        add_pick(position);
    };
    auto focus = Vector3(0.f, 0.f, 0.f);
    int selected_render_index = -1;
    bool const streaming = scene_world && scene_world->update_generation() > 0 &&
        scene_world->source().objects.size() <= scene.objects.size();
    auto const authored_count = physics ? physics->authored_object_count() :
        (scene_world ? scene_world->source().objects.size() : scene.objects.size());
    #include "viewport_predictive_gpu.inc"
    const bool predictive_model_preload_enabled=
        std::getenv("NORTHSTARCPP_QA_DISABLE_PREDICTIVE_MODEL_PRELOAD")==nullptr;
    if(streaming && state->native_model_preloader && camera_pose &&
       predictive_model_preload_enabled) {
        // SceneWorld selects resident cells at both current camera position
        // and predicted velocity/lookahead position. Decode a bounded number
        // of not-yet-visible original YDR/YDD bundles now, on the two model
        // workers, rather than only when the camera first sees their sector.
        // Foreground decodes always retain priority. A speculation limit of
        // four CPU bundles prevents pinning hundreds of gigantic YTD arrays.
        auto& worker=*state->native_model_preloader;
        // Completed speculative decode results are not pinned forever if
        // the camera changes direction before reaching a predicted sector.
        worker.prune_stale_requests();
        const auto& residents=scene_world->resident_indices();
        const auto cap=viewport_detail::NativeModelPreloader::max_background_jobs;
        // Do not compete with an urgent backlog. Prediction is surplus
        // capacity, never a reason to delay a visible native model.
        const auto total_jobs=worker.outstanding();
        // Background CPU work is admission-controlled by actual foreground
        // queue pressure. Decoding 160 MiB future materials while 20+ urgent
        // source models await a worker makes the current camera less stable.
        const auto urgent_depth=worker.foreground_queue_depth();
        const bool idle_capacity=total_jobs<16 && urgent_depth<=1;
        if(std::getenv("NORTHSTARCPP_QA_PREDICTIVE_PRELOAD")) {
            static std::uint64_t qa_preload_admission_frame=0;
            if(++qa_preload_admission_frame<=3 ||
               qa_preload_admission_frame%120==0)
                std::fprintf(stderr,
                    "[QA] [engine.predictive_admission] frame=%llu"
                    " allowed=%u urgent=%zu queued=%zu background=%zu\n",
                    static_cast<unsigned long long>(qa_preload_admission_frame),
                    unsigned(idle_capacity),urgent_depth,total_jobs,
                    worker.background_outstanding());
        }
        if(!residents.empty() && idle_capacity &&
           worker.background_outstanding()<cap) {
            const auto available=cap-worker.background_outstanding();
            const auto n=std::min<std::size_t>(192,residents.size());
            std::vector<std::pair<float,std::size_t>> candidates;
            candidates.reserve(16);
            const auto origin=state->native_predictive_prefetch_cursor%
                residents.size();
            for(std::size_t k=0;k<n;++k) {
                const auto index=residents[(origin+k)%residents.size()];
                if(index>=scene.objects.size() ||
                   scene_world->object_visible(index))continue;
                const auto& object=scene.objects[index];
                if(object.mass>0.f)continue; // dynamic Pawns stay urgent
                const auto& ref=object.node.asset;
                if(ref.empty() || state->cached_meshes.count(ref) ||
                   worker.contains(ref))continue;
                const auto at=ref.find('@');
                const auto asset=ref.substr(0,at);
                if(asset.size()<4 ||
                   (asset.compare(asset.size()-4,4,".ydr")!=0 &&
                    asset.compare(asset.size()-4,4,".ydd")!=0))continue;
                const auto dx=object.position.x-camera_pose->position.x;
                const auto dy=object.position.y-camera_pose->position.y;
                const auto dz=object.position.z-camera_pose->position.z;
                const auto d2=dx*dx+dy*dy+dz*dz;
                if(!std::isfinite(d2))continue;
                candidates.emplace_back(d2,index);
            }
            state->native_predictive_prefetch_cursor=(origin+n)%
                residents.size();
            std::sort(candidates.begin(),candidates.end());
            std::size_t started=0;
            for(auto const& candidate:candidates) {
                if(started>=std::min<std::size_t>(2,available))break;
                auto const& ref=scene.objects[candidate.second].node.asset;
                if(!viewport_detail::safe_native_preload_reference(
                       ref,state->source_project_root))continue;
                if(worker.enqueue(ref,false))++started;
            }
            state->native_predictive_prefetch_started+=started;
            state->native_predictive_prefetch_deferred+=
                candidates.size()>started?candidates.size()-started:0;
            if(std::getenv("NORTHSTARCPP_QA_PREDICTIVE_PRELOAD")) {
                static std::uint64_t qa_predictive_frames=0;
                if(++qa_predictive_frames<=3 || qa_predictive_frames%120==0)
                    std::fprintf(stderr,
                        "[QA] [engine.predictive_residency] frame=%llu"
                        " scanned=%zu candidates=%zu enqueued=%zu"
                        " background=%zu total=%zu\n",
                        static_cast<unsigned long long>(qa_predictive_frames),
                        n,candidates.size(),started,
                        worker.background_outstanding(),worker.outstanding());
            }
        }
    }
    if (streaming) {
        // Per-scene CPU mesh storage must obey verified cell residency.
        // The D3D11 provider uploads the currently submitted triangle list
        // each frame; it does not own persistent per-entity OBJ GPU handles.
        // Drop cached OBJ meshes not used by the current visible frame, while
        // retaining the selected item in editor authoring mode.
        // Reuse CPU scratch and borrow asset names during this draw.
        // Avoid per-visible-mesh string copies and hash node allocations.
        auto& active_meshes=state->active_mesh_residency;
        auto const spawned_count=scene.objects.size()>authored_count
            ? scene.objects.size()-authored_count : 0u;
        active_meshes.begin(scene_world->visible_indices().size() +
            spawned_count+1);
        auto include_mesh=[&](std::size_t i) {
            auto const& object=scene.objects[i];
            auto const equipped=appearance_paths.find(object.node.id);
            active_meshes.include(equipped==appearance_paths.end()?
                object.node.asset:equipped->second);
        };
        for(auto const i:scene_world->visible_indices())include_mesh(i);
        // Spawned objects are persistent runtime entities, not authored cells.
        for(std::size_t i=authored_count;i<scene.objects.size();++i)
            if(scene.objects[i].node.visible) include_mesh(i);
        if(selected>=0 && static_cast<std::size_t>(selected)<scene.objects.size())
            include_mesh(static_cast<std::size_t>(selected));
        // Selected HLOD clusters require original source meshes for baking.
        // Other unloaded sectors still release their CPU mesh data.
        for(auto const& proxy:scene_world->hlod_proxies())
            for(auto const i:proxy.members)
                if(i<scene.objects.size())include_mesh(i);
        active_meshes.finish();
        for(auto it=state->cached_meshes.begin();it!=state->cached_meshes.end();) {
            if(!active_meshes.contains(it->first)) {
                state->cached_native_skins.erase(it->first);
                it=state->cached_meshes.erase(it);
            } else ++it;
        }
        // Release borrowed string_views before the caller can change Scene.
        // Retain asset key views until GPU submission finishes.
    }
    // Geometry indices are prepared once and borrowed by the actor loop.
    auto geometry_frame=viewport_detail::prepare_geometry_frame(
        scene,physics!=nullptr,gizmo!=nullptr,state->invalid_meshes);
    auto const& visual_yaw_by_id=geometry_frame.visual_yaw_by_id;
    auto const& character_entities=geometry_frame.character_entities;
    auto const& visualized_pawns=geometry_frame.visualized_pawns;
    // Conservative CPU broad-phase for runtime AND editor scene navigation.
    // Only simple static cubes with known authored extents may be rejected.
    // Native meshes, selection, physics bodies, attachments, collision tools,
    // viewmodels and unknown bounds always retain their original draw path.
    auto visibility_frame=viewport_detail::prepare_visibility_frame(
        camera_pose,gizmo,selected,state->window_handle);
    auto& visibility_pass=visibility_frame.pass;
    const bool editorCulling=visibility_frame.editor_culling;
    const auto qa_r1=qa_render_breakdown?RenderClock::now():qa_r0;
    // Poll each unresolved shared YDR once per frame; do not run the
    // filesystem security/path checks for each of its world placements.
    // Borrowed names outlive this function through its const Scene input.
    std::unordered_set<std::string_view> unresolved_native_this_frame;
    unresolved_native_this_frame.reserve(256);
    std::size_t qa_native_unique_checks=0,qa_native_pending_skips=0;
    double qa_native_path_ms=0.;
    // Do not let CPU secondary dynamics of arbitrary crowd actors consume
    // the entire render budget. Skinning and visibility remain unrestricted.
    // A focused/possessed actor retains its detailed simulation. For crowd
    // actors, opt in to CPU dynamics only when its measured cost fits.
    static const bool crowd_cpu_secondary=[]{
        auto const* flag=std::getenv("NORTHSTARCPP_ENABLE_CROWD_CPU_SECONDARY");
        return flag&&flag[0]=='1';
    }();
    // Diagnostic reference for the pre-v8 selection policy, used only
    // in controlled A/B viewport tests.
    static const bool qa_legacy_secondary=std::getenv("NORTHSTARCPP_QA_LEGACY_CROWD_SECONDARY")!=nullptr;
    std::size_t qa_legacy_secondary_remaining=8;
    double secondary_ms_remaining=2.0;

    viewport_detail::HlodOriginalFallback hlod_originals(scene.objects.size());
    // Reuse the exact actor pipeline for both ordinary visibility and HLOD
    // recovery: native instances, masked materials, wind, skin and picking.
    auto draw_actors=[&](bool hlod_fallback_pass) {
    for (auto const i : skeletal_frame.order) {
        if(hlod_fallback_pass && !hlod_originals.contains(i))continue;
        if(trace_armament &&
           skeletal_frame.attachments.count(scene.objects[i].node.id)) {
            static unsigned trace_count=0;
            if(trace_count++<14u || trace_count%40u==0u) {
                auto const& item=scene.objects[i];
                northstarcpp::diagnostics::console::logf("[INFO] [engine.viewport]"
                    " attached_input id=%llu asset='%s' visible=%u size=%.3f"
                    " index=%zu authored=%zu streamed=%u\\n",
                    static_cast<unsigned long long>(item.node.id),
                    item.node.asset.c_str(),unsigned(item.node.visible),
                    item.size,i,authored_count,unsigned(streaming));
            }
        }
        // Keep the selected editor entity editable even when HLOD substitutes
        // its authored draw; the proxy is still allowed behind selection.
        // A bone-attached actor follows its animated owner. Its original
        // authored world cell is obsolete once the weapon is equipped.
        auto const& object=scene.objects[i];
        auto const* view=frame_index.first_person(object.node.id);
        auto const binding=skeletal_frame.attachments.find(object.node.id);
        bool const bone_attached=binding!=skeletal_frame.attachments.end();
        bool const ordinary_draw=!streaming || view || bone_attached ||
            i>=authored_count || scene_world->object_visible(i) ||
            (selected>=0 && i==static_cast<std::size_t>(selected));
        if(!hlod_originals.draw_in_pass(i,ordinary_draw,hlod_fallback_pass))
            continue;
        current_pick_entity=object.node.id;
        if(collect_pick && current_pick_entity &&
           !state->pick_entity_actor.emplace(current_pick_entity,
               static_cast<int>(i)).second)
            pick_complete=false; // duplicated stable ECS identity
        // Visibility is an authored actor property, not only a runtime-spawn
        // flag. In particular, the Editor Outliner's eye must hide original
        // NSCN objects as well as newly spawned ones.
        if (!object.node.visible) continue;
        // Detail controls native asset draw distance, never mesh reduction.
        // Cinematic renders the original triangles at all authored distances.
        if(camera_pose && !gizmo && !view && state->detail_level!="cinematic" &&
           !localPawn(object)) {
            auto const& asset=object.node.asset;
            auto const end=asset.find('@');
            bool const native=end>=4u &&
                (asset.compare(end-4u,4u,".ydr")==0 ||
                 asset.compare(end-4u,4u,".ydd")==0);
            if(native) {
                float const max_distance=state->detail_level=="balanced"?180.f:
                    state->detail_level=="high"?480.f:1200.f;
                // The attachment's camera distance is measured from its
                // parent, never from the weapon's obsolete spawn transform.
                auto const anchor=bone_attached?
                    skeletal_frame.attachment_anchor(scene,object.node.id)
                        .value_or(object.position):object.position;
                auto const dx=anchor.x-camera_pose->position.x;
                auto const dy=anchor.y-camera_pose->position.y;
                auto const dz=anchor.z-camera_pose->position.z;
                if(dx*dx+dy*dy+dz*dz>max_distance*max_distance)continue;
            }
        }
        if((fps || (camera_pose && selected==-2)) && !view &&
           localPawn(object))continue;
        bool const fps_arms=view && camera_pose;
        bool const fps_body=fps_arms && view->full_body;
        if(visibility_pass && !fps_arms && !bone_attached &&
           object.mass==0.f && object.node.asset.empty() &&
           !localPawn(object) &&
           (selected<0 || i!=static_cast<std::size_t>(selected))) {
            float radius=std::max(8.f,std::abs(object.size)*2.f);
            if(editorCulling && scene.version>=3) {
                const float scale=std::max({std::abs(object.node.scale.x),
                    std::abs(object.node.scale.y),
                    std::abs(object.node.scale.z),1.f});
                // Conservative bounds: never cull a partially visible
                // rotated, scaled or near-plane-intersecting proxy.
                radius*=scale;
            }
            if(!visibility_pass->visible({
                object.position.x,object.position.y,object.position.z,radius}))
                continue;
        }
        auto cube=viewport_detail::prepare_actor_transform(scene,i,physics,
            visual_yaw_by_id,view,camera_pose);
        Vector3 position{cube.x,cube.y,cube.z};
        // Child geometry remains local to its own YDD pivot; the parent hand
        // provides the complete world-space rotation and translation.
        if(bone_attached) {
            auto const& a=binding->second;
            const auto resolved=skeletal_frame.attachment_transform(a,camera_pose);
            if(!resolved)continue;
            auto const& transform=*resolved;
            position={transform.elements[3][0],
                      transform.elements[3][1],
                      transform.elements[3][2]};
            cube.x=position.x;cube.y=position.y;cube.z=position.z;
            if(object.size<=0.f)continue;
            if(state->reported_socket_attachments.insert(object.node.id).second)
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.scene] bone_attachment=PASS child=%llu parent=%llu joint=%s at=(%.3f,%.3f,%.3f) axis_z=(%.3f,%.3f,%.3f)\n",
                    static_cast<unsigned long long>(object.node.id),
                    static_cast<unsigned long long>(a.parent),
                    a.bone.c_str(),position.x,position.y,position.z,
                    transform.elements[2][0],
                    transform.elements[2][1],
                    transform.elements[2][2]);
            for(unsigned row=0;row<3;++row)
                for(unsigned col=0;col<3;++col)
                    cube.rotation[row*3+col]=
                        transform.elements[col][row]/object.size;
        }
        auto const* material_ref=frame_index.material(object.node.id);
        bool const has_material=material_ref!=nullptr;
        // First-party foundation geometry, authored from the active Qt
        // Editor palette. The GPU triangle stream is shared with game runtime
        // and remains behind WorldPartition's verified visibility check.
        auto const* native_shape=frame_index.procedural(object.node.id);
        if(state->triangle_api && native_shape &&
           object.node.asset.empty()) {
            auto const& component=*native_shape;
            auto found=state->cached_geometry.find(component.payload);
            if(found==state->cached_geometry.end()) {
                NorthStarGeometryRequest request{};
                if(!decode_geometry_primitive_component(component,request))
                    throw std::runtime_error("Unsupported engine.geometry component");
                if(!state->geometry_service)
                    state->geometry_service=std::make_unique<GeometryService>();
                if(state->cached_geometry.size()>=128)
                    state->cached_geometry.clear();
                auto geometry=state->geometry_service->generate(request);
                found=state->cached_geometry.emplace(component.payload,
                                                       std::move(geometry)).first;
            }
            auto const& geometry=found->second;
            if(has_material) {
                auto& batch=material_vertices(*material_ref);
                viewport_detail::append_procedural_geometry(
                    batch,geometry,object,cube,pick_triangles,
                    collect_pick,current_pick_entity,pick_complete);
                if(static_cast<int>(i)==selected || (selected==-2 && localPawn(object)))
                    focus=position;
                continue;
            }
            if(geometry.indices.size()%3!=0 ||
               mesh_vertices.size()+geometry.indices.size()>300000)
                throw std::runtime_error("Scene procedural geometry triangle budget exceeded");
            std::uint32_t const color=static_cast<int>(i)==selected ?
                0xffd474u : object.color;
            for(auto const vertex:geometry.indices) {
                auto const offset=static_cast<std::size_t>(vertex)*3u;
                float const x=geometry.xyz[offset]*object.size;
                float const y=geometry.xyz[offset+1u]*object.size;
                float const z=geometry.xyz[offset+2u]*object.size;
                mesh_vertices.push_back({
                    object.position.x+cube.rotation[0]*x+cube.rotation[1]*y+
                        cube.rotation[2]*z,
                    object.position.y+cube.rotation[3]*x+cube.rotation[4]*y+
                        cube.rotation[5]*z,
                    object.position.z+cube.rotation[6]*x+cube.rotation[7]*y+
                        cube.rotation[8]*z,
                    color});
                auto const& v=mesh_vertices.back();
                add_pick({v.x,v.y,v.z});
            }
            if(static_cast<int>(i)==selected || (selected==-2 && localPawn(object)))
                focus=position;
            continue;
        }
        // Do not silently use an unrelated sample character for an actor
        // without an authored model. The Inspector is the source of truth
        // for player geometry, including prefab child nodes. In the editor,
        // an unbound player remains selectable in Outliner but is not a cube.
        // Borrow the scene's immutable asset name; avoid a heap copy per
        // visible placement per frame (important for >17k city instances).
        // A single scene entity renders its slot-composed YDD under a stable
        // animation identity. The virtual resource uses the normal GPU/CPU
        // skinned-mesh caching pipeline; only the model key changes on equip.
        auto const equipped=appearance_paths.find(object.node.id);
        std::string appearance_path=equipped==appearance_paths.end()?
            std::string{}:equipped->second;
        if(appearance_path.empty() && camera_pose) {
            constexpr char prefix[]="models/wildfrontier/foliage/wild_grass_lod";
            const auto marker=object.node.asset.find(prefix);
            if(marker!=std::string::npos && marker+sizeof(prefix)-1<object.node.asset.size()) {
                const auto digit=object.node.asset[marker+sizeof(prefix)-1];
                if(digit>='0' && digit<='2') {
                    const float distance=std::hypot(
                        object.position.x-camera_pose->position.x,
                        object.position.z-camera_pose->position.z);
                    const auto source=static_cast<std::uint8_t>(digit-'0');
                    auto [it,inserted]=state->grass_lod_state.emplace(object.node.id,source);
                    auto target=it->second;
                    if(target==0 && distance>13.f)target=distance>42.f?2u:1u;
                    else if(target==1) {
                        if(distance<8.f)target=0;
                        else if(distance>42.f)target=2;
                    } else if(target==2 && distance<32.f)target=distance<8.f?0u:1u;
                    it->second=target;
                    if(target!=source) {
                        appearance_path=object.node.asset;
                        appearance_path[marker+sizeof(prefix)-1]=char('0'+target);
                    }
                }
            }
        }
        std::string const& resource_path=appearance_path.empty()?
            object.node.asset:appearance_path;
        if(resource_path.empty() && gizmo &&
           visualized_pawns.count(object.node.id)) {
            if(static_cast<int>(i)==selected)focus=position;
            continue; // a genuine child model represents this logical Pawn
        }
        if(resource_path.empty() && gizmo &&
           character_entities.count(object.node.id) &&
           !native_shape) {
            // Game View hides the editor helper and its picking geometry,
            // never an authored mesh, appearance binding or primitive.
            if(!gizmo->show_actor_markers)continue;
            auto const marker_start=mesh_vertices.size();
            if(state->triangle_api &&
               editor_character_marker::append(mesh_vertices,object,
                   static_cast<int>(i)==selected)) {
                for(auto k=marker_start;k<mesh_vertices.size();++k) {
                    auto const& v=mesh_vertices[k];
                    add_pick({v.x,v.y,v.z});
                }
                if(static_cast<int>(i)==selected)focus=position;
                continue;
            }
            // Renderer extension unavailable or triangle budget exhausted;
            // fall through to the old cube proxy rather than hiding the actor.
            if(state->warned_unbound_players.insert(object.node.id).second)
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [editor.viewport] Pawn ID %llu has no model asset; "
                    "using fallback proxy (assign a YDD/YDR/OBJ).\n",
                    static_cast<unsigned long long>(object.node.id));
            // Proceed to the fallback proxy.
        }
        auto const selector=resource_path.find('@');
        std::string_view const extpath(resource_path.data(),
            selector==std::string::npos?resource_path.size():selector);
        const bool is_native_asset=extpath.size()>4 &&
            (extpath.compare(extpath.size()-4,4,".ydd")==0 ||
             extpath.compare(extpath.size()-4,4,".ydr")==0);
        bool const is_scene_mesh=extpath.size()>4 &&
            (extpath.compare(extpath.size()-4,4,".obj")==0 ||
             extpath.compare(extpath.size()-4,4,".ydd")==0 ||
             extpath.compare(extpath.size()-4,4,".ydr")==0);
        // Never represent a referenced native mesh as a normal color cube:
        // a missing renderer extension is a capability error, not a model.
        if(is_scene_mesh && (!state->triangle_api || !state->project_assets))
            throw std::runtime_error(
                "Scene mesh requires engine.render triangles ABI and mounted "
                "engine.assets VFS. Check the selected provider.");
        if (state->triangle_api && state->project_assets && is_scene_mesh) {
            if(state->invalid_meshes.count(resource_path)) {
                ++state->asset_stats.invalid_meshes;
                continue;
            }
            auto found=state->cached_meshes.find(resource_path);
            if (found==state->cached_meshes.end()) {
                if(!unresolved_native_this_frame.emplace(resource_path).second) {
                    ++qa_native_pending_skips;
                    continue;
                }
                ++qa_native_unique_checks;
                try {
                const auto qa_path_start=qa_render_breakdown?
                    RenderClock::now():RenderClock::time_point{};
                // Native YDD/YDR paths are validated by the decoder worker
                // directly before file access. OBJ still retains synchronous
                // symlink and traversal validation here.
                if (!is_native_asset && !state->source_project_root.empty()) {
                    auto relative=std::filesystem::u8path(std::string(extpath));
                    if(relative.is_absolute())
                        throw std::invalid_argument("Invalid absolute scene OBJ reference");
                    auto cursor=state->source_project_root;
                    if(!std::filesystem::exists(cursor/relative))
                        cursor/="assets";
                    for (auto const& part:relative) {
                        if (part=="." || part==".." || part.is_absolute())
                            throw std::invalid_argument("Unsafe mesh virtual path");
                        cursor/=part;
                        if (std::filesystem::is_symlink(cursor))
                            throw std::invalid_argument("Redirected OBJ mesh asset");
                    }
                }
                if(qa_render_breakdown)
                    qa_native_path_ms+=std::chrono::duration<double,std::milli>(
                        RenderClock::now()-qa_path_start).count();
                if(extpath.compare(extpath.size()-4,4,".ydd")==0 ||
                   extpath.compare(extpath.size()-4,4,".ydr")==0) {
                    auto const t_native=std::chrono::steady_clock::now();
                    // Never decode YDR/YDD or their high-res YTD dependencies
                    // on the renderer/GUI thread. Missing assets are queued
                    // and rendered as soon as the full bundle is ready.
                    if(!state->native_model_preloader)
                        throw std::runtime_error("Native model preloader unavailable");
                    std::optional<NativeModelResource> decoded;
                    // Reuse a full original bundle decoded for a future cell.
                    // Its material images were moved into stable project cache
                    // before predictive GPU staging began.
                    auto predicted=state->predictive_models.find(resource_path);
                    if(predicted!=state->predictive_models.end()) {
                        decoded.emplace(std::move(predicted->second));
                        state->predictive_models.erase(predicted);
                    } else {
                        std::exception_ptr failure;
                        auto const status=state->native_model_preloader->take(
                            resource_path,decoded,failure);
                        if(status==viewport_detail::NativeModelPreloader::Status::missing) {
                            state->native_model_preloader->enqueue(resource_path,true);
                            continue;
                        }
                        if(status==viewport_detail::NativeModelPreloader::Status::pending)
                            continue;
                        if(status==viewport_detail::NativeModelPreloader::Status::failed)
                            std::rethrow_exception(failure);
                    }
                    if(!decoded)
                        throw std::runtime_error("Empty decoded native model");
                    auto native=std::move(*decoded);
                    auto const native_ms=std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now()-t_native).count();
                    if(native_ms>100)northstarcpp::diagnostics::console::logf(
                        "[PERF] [engine.assets] native_model %s %lld ms\n",
                        resource_path.c_str(),static_cast<long long>(native_ms));
                    if(!native.unresolved_materials.empty())
                        northstarcpp::diagnostics::console::logf(
                            "[WARN] [engine.assets] Model '%s': %zu unresolved YMAT slots; "
                            "using neutral PBR fallbacks.\\n",
                            resource_path.c_str(),native.unresolved_materials.size());
                    for(auto& entry:native.materials)
                        state->cached_materials.try_emplace(
                            entry.first,std::move(entry.second));
                    if(native.has_skin()) {
                        State::NativeRig rig{};
                        rig.skeleton=std::move(*native.skeleton);
                        rig.weights=std::move(native.vertex_skin);
                        rig.mesh_to_skeleton=native.mesh_to_skeleton;
                        try{
                            const auto ref=resource_path.substr(0,resource_path.find('@'))+".endorphin";
                            if(state->project_assets->size(ref)>0){
                                auto bytes=state->project_assets->read(ref);
                                auto profile=endorphin::parse_profile(std::string(bytes.begin(),bytes.end()),rig.skeleton);
                                if(!profile.skin_fit_sections.empty()){
                                    auto fit=endorphin::fit_support_skin(rig.skeleton,profile,native.mesh,
                                        rig.mesh_to_skeleton,rig.weights);
                                    if(!fit)throw std::runtime_error("Support skin-fit section mismatch");
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.skin.fit] model=%s sections=%zu vertices=%zu corrected=%zu\n",
                                        resource_path.c_str(),fit->sections,fit->vertices,fit->changed);
                                }
                            }
                        }catch(std::exception const& error){
                            if(std::string(error.what()).find("Asset not found:")==std::string::npos)
                                northstarcpp::diagnostics::console::logf("[WARN] [engine.skin.fit] %s: %s\n",
                                    resource_path.c_str(),error.what());
                        }
                        rig.presentation_basis=viewport_detail::skeletal_presentation_basis(
                            native.mesh_to_skeleton);
                        // Native rig owns optional authored grip profile data,
                        // parsed only when loading the YDD/YMT.
                        auto const mesh_asset=std::filesystem::path(resource_path);
                        if(mesh_asset.parent_path().filename()=="models") {
                            auto const profile_path=
                                (mesh_asset.parent_path().parent_path()/
                                "animations"/"weapon_grips.xml").generic_string();
                            try {
                                if(state->project_assets->size(profile_path)>0) {
                                    auto const bytes=state->project_assets->read(profile_path);
                                    rig.weapon_grips=viewport_detail::parse_weapon_grips_xml(
                                        std::string_view(
                                            reinterpret_cast<char const*>(bytes.data()),
                                            bytes.size()));
                                }
                            }catch(std::exception const& e) {
                                northstarcpp::diagnostics::console::logf(
                                    "[WARN] [engine.animation] Invalid grip XML %s: %s\n",
                                    profile_path.c_str(),e.what());
                            }
                        }
                        // Optional original woman_base firearm animation.
                        // Source upper body is layered over physical locomotion.
                        if(mesh_asset.parent_path().filename()=="models") {
                            auto const aim_path=(mesh_asset.parent_path().parent_path()/
                                "animations"/"pistol_aim.ycd").generic_string();
                            try {
                                if(state->project_assets->size(aim_path)>0) {
                                    auto clips=load_skeletal_clips(
                                        *state->project_assets,aim_path,
                                        {"pistol_aim"},rig.skeleton);
                                    if(clips.size()!=1)
                                        throw std::runtime_error("original pistol aim clip unavailable");
                                    rig.original_pistol_aim_ref=aim_path+"@pistol_aim";
                                    rig.clips.emplace(rig.original_pistol_aim_ref,
                                        std::move(clips.front()));
                                }
                            }catch(std::exception const& error) {
                                northstarcpp::diagnostics::console::logf(
                                    "[WARN] [engine.animation] pistol stance %s: %s\n",
                                    aim_path.c_str(),error.what());
                            }
                        }
                        // Original character-side reload, distinct from weapon-only p-reload.
                        if(mesh_asset.parent_path().filename()=="models") {
                            auto const reload_path=(mesh_asset.parent_path().parent_path()/
                                "animations"/"pistol_reload_body.ycd").generic_string();
                            try {
                                auto const reload_bytes=state->project_assets->size(reload_path);
                                northstarcpp::diagnostics::console::logf(
                                    "[INFO] [engine.animation] body_reload_vfs path=%s bytes=%zu\n",
                                    reload_path.c_str(),std::size_t(reload_bytes));
                                if(reload_bytes>0) {
                                    auto clips=load_skeletal_clips(
                                        *state->project_assets,reload_path,
                                        {"pistol_reload_body"},rig.skeleton);
                                    if(clips.size()!=1)
                                        throw std::runtime_error(
                                            "original pistol body reload unavailable");
                                    rig.original_pistol_reload_ref=
                                        reload_path+"@pistol_reload_body";
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.animation] body_reload_loaded %s\n",
                                        reload_path.c_str());
                                    rig.clips.emplace(rig.original_pistol_reload_ref,
                                        std::move(clips.front()));
                                }
                            }catch(std::exception const& error) {
                                northstarcpp::diagnostics::console::logf(
                                    "[WARN] [engine.animation] pistol body reload %s: %s\n",
                                    reload_path.c_str(),error.what());
                            }
                        }
                        // Preserve original RED4 pistol finger curls as an
                        // independent track. They are applied ONLY to finger
                        // joints, never wrist, arm, spine or weapon sockets.
                        if(mesh_asset.parent_path().filename()=="models") {
                            auto const finger_path=(mesh_asset.parent_path().parent_path()/
                                "animations"/"pistol_fingers.ycd").generic_string();
                            try {
                                if(state->project_assets->size(finger_path)>0) {
                                    auto clips=load_skeletal_clips(
                                        *state->project_assets,finger_path,
                                        {"pistol_fingers"},rig.skeleton);
                                    if(clips.size()!=1)
                                        throw std::runtime_error(
                                            "original pistol finger clip unavailable");
                                    rig.original_pistol_fingers_ref=
                                        finger_path+"@pistol_fingers";
                                    rig.clips.emplace(rig.original_pistol_fingers_ref,
                                        std::move(clips.front()));
                                }
                            }catch(std::exception const& error) {
                                northstarcpp::diagnostics::console::logf(
                                    "[WARN] [engine.animation] pistol fingers %s: %s\n",
                                    finger_path.c_str(),error.what());
                            }
                        }
                        state->cached_native_skins.try_emplace(
                            resource_path,std::move(rig));
                    }
                    found=state->cached_meshes.emplace(
                        resource_path,std::move(native.mesh)).first;
                } else {
                    auto model=load_scene_mesh(
                        *state->project_assets,resource_path);
                    found=state->cached_meshes.emplace(
                        resource_path,std::move(model)).first;
                }
                } catch(std::exception const& error) {
                    ++state->asset_stats.invalid_meshes;
                    if(state->invalid_meshes.insert(resource_path).second)
                        state->warn_asset("mesh",resource_path,error);
                    continue; // Only this authored mesh is omitted.
                }
            }
            if(found->second.indices.empty()) {
                ++state->asset_stats.invalid_meshes;
                continue;
            }
            ++state->asset_stats.native_meshes;
            auto foliage_profile_for=[&](std::string const& ref) -> FoliageWindResponse const* {
                if(ref.empty())return nullptr;
                const auto material=state->cached_materials.find(ref);
                if(material==state->cached_materials.end() ||
                   !material->second.foliage_wind.active())return nullptr;
                return &material->second.foliage_wind;
            };
            float foliage_bend_margin=0.f;
            if(!bone_attached) {
                if(has_material) {
                    if(auto const* response=foliage_profile_for(*material_ref))
                        foliage_bend_margin=response->max_bend_m;
                } else {
                    for(auto const& section:found->second.sections)
                        if(auto const* response=foliage_profile_for(section.material_reference))
                            foliage_bend_margin=std::max(foliage_bend_margin,response->max_bend_m);
                }
            }
            if(!bone_attached && resource_path.find("wild_grass_lod")!=std::string::npos) {
                const float scale=std::abs(object.size)*std::max({std::abs(object.node.scale.x),
                    std::abs(object.node.scale.y),std::abs(object.node.scale.z)});
                foliage_bend_margin+=.55f*(found->second.maximum.y-found->second.minimum.y)*scale;
            }
            // The original geometry is now decoded/cached. Reject unmoving
            // off-camera sections before animation pose lookup, mesh-specific
            // preparation, material resolution and GPU submissions. The later
            // native bounds test remains as a conservative backstop.
            // Opt-in until full pixel-parity acceptance. Early culling can
            // alter asset prefetch timing, so keep the proven late path as
            // the production default even though the bounds test is safe.
            static const bool enable_early_mesh_cull=[] {
                auto const* flag=std::getenv(
                    "NORTHSTARCPP_ENABLE_EARLY_MESH_CULL");
                return flag && flag[0]=='1';
            }();
            if((enable_early_mesh_cull || editorCulling) && visibility_pass &&
               (!gizmo || editorCulling) &&
               (selected<0 || i!=static_cast<std::size_t>(selected)) &&
               object.mass==0.f && !bone_attached && !view &&
               !state->cached_native_skins.count(resource_path)) {
                auto sphere=viewport_detail::native_visibility_sphere(
                    found->second,cube,position,object.size);
                sphere.radius+=foliage_bend_margin;
                if(!visibility_pass->visible(sphere))continue;
            }
            auto const* attached_view=bone_attached?
                frame_index.first_person(binding->second.parent):nullptr;
            bool const ads_attachment=attached_view && attached_view->aim_down_sights;
            if(camera_pose && bone_attached &&
               (qa_weapon_frames || trace_armament ||
                (trace_ads && ads_attachment))) {
                static bool reported_frustum=false;
                if(!reported_frustum || qa_weapon_frames ||
                   (trace_ads && ads_attachment)) {
                    reported_frustum=true;
                    const auto sy=std::sin(camera_pose->yaw);
                    const auto cy=std::cos(camera_pose->yaw);
                    const auto sp=std::sin(camera_pose->pitch);
                    const auto cp=std::cos(camera_pose->pitch);
                    const Vector3 f{sy*cp,sp,cy*cp},r{cy,0.f,-sy};
                    const Vector3 u{-sy*sp,cp,-cy*sp};
                    auto dot=[](Vector3 a,Vector3 b) {
                        return a.x*b.x+a.y*b.y+a.z*b.z;
                    };
                    const float scale=std::tan(camera_pose->fov_y_degrees*
                        0.008726646259971648f);
                    std::size_t ahead=0,visible=0;
                    float nearest=1.e7f,furthest=-1.e7f;
                    for(auto const& v:found->second.vertices) {
                        const auto pt=transformed({v.position.x*object.size,
                            v.position.y*object.size,v.position.z*object.size},
                            cube,position);
                        const auto d=pt-camera_pose->position;
                        const float depth=dot(d,f);
                        nearest=std::min(nearest,depth);
                        furthest=std::max(furthest,depth);
                        if(depth<=camera_pose->near_plane)continue;
                        ++ahead;
                        if(std::abs(dot(d,r))<depth*scale*camera_aspect &&
                           std::abs(dot(d,u))<depth*scale)++visible;
                    }
                    northstarcpp::diagnostics::console::logf(
                        "[INFO] [engine.viewport] attached_frustum"
                        " total=%zu ahead=%zu in_view=%zu"
                        " min=%.3f max=%.3f pos=(%.3f,%.3f,%.3f)"
                        " eye=(%.3f,%.3f,%.3f) yaw=%.3f pitch=%.3f ads=%u\n",
                        found->second.vertices.size(),ahead,visible,
                        nearest,furthest,position.x,position.y,position.z,
                        camera_pose->position.x,camera_pose->position.y,
                        camera_pose->position.z,camera_pose->yaw,camera_pose->pitch,
                        unsigned(ads_attachment));
                }
            }
            if(trace_armament &&
               skeletal_frame.attachments.count(object.node.id)) {
                static unsigned trace_loaded=0;
                if(trace_loaded++<12u || trace_loaded%45u==0u)
                    northstarcpp::diagnostics::console::logf(
                        "[INFO] [engine.viewport] attached_mesh_ready"
                        " path='%s' vertices=%zu triangles=%zu\\n",
                        resource_path.c_str(),found->second.vertices.size(),
                        found->second.indices.size()/3u);
            }
            // First-person arms are a native scene mesh, not an unsupported
            // Character ABI or a billboard. Keep material UV and YCD skinning.
            // The armed first-person player's own head and chest must never
            // depth-occlude the pistol, even immediately after ADS release or
            // a shot. Crop ONLY the local FPS render to original distal
            // forearm/hand triangles; keep the full rig/world body unchanged.
            // Weapon grip is a skeletal IK request, never a request to crop
            // the entire full-body character down to hands-only geometry.
            const bool first_person_arm_mesh=
                viewport_detail::isolate_first_person_arms(
                    fps_arms,view,object.node.layer=="FirstPersonArms") ||
                (fps_arms && skeletal_frame.wants_hand_grip(object.node.id));
            // ADS retains the skinned body/weapon world transform but displays
            // both complete arms, without rendering the head/torso over the
            // sight picture. The socket still follows the world-space pose.
            auto arms_skin=state->cached_native_skins.find(resource_path);
            if(first_person_arm_mesh && arms_skin==state->cached_native_skins.end()) {
                if(state->invalid_meshes.insert(resource_path+"#arms").second)
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.assets] Arm viewmodel has no native YMT skin: %s\n",
                        resource_path.c_str());
                continue;
            }
            if(first_person_arm_mesh &&
               arms_skin->second.first_person_arm_vertices.empty()) {
                auto& mask=arms_skin->second.first_person_arm_vertices;
                auto const& rig=arms_skin->second;
                mask=viewport_detail::first_person_arm_visibility(
                    rig.skeleton,rig.weights);
                const auto selected=static_cast<std::size_t>(
                    std::count(mask.begin(),mask.end(),std::uint8_t{1}));
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.character] Native first-person complete"
                    " arm vertices=%zu/%zu (clavicle-to-fingertip)\\n",
                    selected,mask.size());
            }
            auto const* fps_skin_mask=first_person_arm_mesh?
                &arms_skin->second.first_person_arm_vertices:nullptr;
            // Optional scene v1 component payload:
            // animations/weapon/pistol/military-pistol.ycd@p-fire
            // Only this entity animates; the shared native model is immutable.
            MeshAsset const* selected_mesh=&found->second;
            std::vector<math::float4x4> const* gpu_skin_pose=nullptr;
            bool resident_skin_drawn=false;
            math::float4x4 mesh_world;
            std::optional<viewport_detail::SkinFrameBatches::Palette> gpu_skin_palette;
            auto const animation=animation_bindings.find(object.node.id);
            auto rig_it=state->cached_native_skins.find(resource_path);
            auto graph_binding=graph_bindings.find(object.node.id);
            bool const graph_mode=graph_binding!=graph_bindings.end();
            // Only explicitly opted-in NPC actors use source-independent
            // locomotion until their own YCD/Animation Graph is available.
            bool const procedural_npc=!graph_mode &&
                animation==animation_bindings.end() &&
                skeletal_frame.procedural_humanoids.count(object.node.id)>0;
            auto const prior_pose=state->native_playback.find(object.node.id);
            bool const has_retained_pose=prior_pose!=state->native_playback.end() &&
                                         prior_pose->second.pose_ready;
            if((animation!=animation_bindings.end() || graph_mode ||
                procedural_npc || has_retained_pose) &&
               rig_it!=state->cached_native_skins.end()) {
                auto& rig=rig_it->second;
                // Preserve legacy rigs and physical ragdoll paths.
                const bool advanced_deformation=
                    advanced_deformation_entities.count(object.node.id)!=0 &&
                    rig.skeleton.joints.size()>71 &&
                    !rig.skeleton.secondary_palette_constraints.empty() &&
                    !fps_skin_mask;
                const bool wants_grip=camera_pose &&
                    skeletal_frame.wants_hand_grip(object.node.id);
                viewport_detail::WeaponFingerProfile const* grip_profile=nullptr;
                if(wants_grip && rig.weapon_grips) {
                    grip_profile = rig.weapon_grips->find(frame_index.weapon_grip(object.node.id));
                }
                auto publish_pose_sockets=[&](SkeletonPose const& pose,bool allow_reframe) {
                    skeletal_frame.publish_sockets(object.node.id,rig.skeleton,pose,
                        rig.mesh_to_skeleton,mesh_world);
                    if(!allow_reframe || !fps_arms || !grip_profile)return;
                    for(auto const& [child_id,attachment]:skeletal_frame.attachments) {
                        // Reload uses the real animated wrist socket, but it is still
                        // a local first-person viewmodel: apply the shared
                        // render-only position correction to it as well.
                        if(attachment.parent!=object.node.id ||
                           (!attachment.camera_forward && !view->weapon_reload))
                            continue;
                        auto const* weapon=skeletal_frame.scene_object(scene,child_id);
                        if(!weapon || !weapon->node.visible)continue;
                        auto const gun=skeletal_frame.attachment_transform(
                            attachment,camera_pose);
                        if(!gun)continue;
                        auto const sight=grip_profile->rear_sight;
                        const auto rear=gun->transform_position(sight);
                        float fit_depth=.11f;
                        if(auto const mesh=state->cached_meshes.find(weapon->node.asset);
                           mesh!=state->cached_meshes.end())
                            fit_depth=viewport_detail::ads_weapon_fit_depth(
                                *camera_pose,camera_aspect,*gun,sight,
                                mesh->second.minimum,mesh->second.maximum);
                        // ADS centres the real iron sights on the optical axis.
                        // Hip-fire/reload must ALSO stay inside the FPS view:
                        // otherwise an off-axis camera/head-capsule pose can
                        // lift the wrist socket above the entire frustum.
                        // This is a shared render-only translation of Abby's
                        // skin AND weapon sockets; no camera/physics/ballistic
                        // transforms are changed.
                        const bool iron_sights=view->aim_down_sights &&
                            !view->weapon_reload;
                        CameraPose render_target=*camera_pose;
                        if(!iron_sights) {
                            const auto sy=std::sin(camera_pose->yaw);
                            const auto cy=std::cos(camera_pose->yaw);
                            const auto sp=std::sin(camera_pose->pitch);
                            const auto cp=std::cos(camera_pose->pitch);
                            const Vector3 right{cy,0.f,-sy};
                            const Vector3 up{-sy*sp,cp,-cy*sp};
                            constexpr float hip_right=.12f,hip_down=.11f;
                            render_target.position=
                                camera_pose->position+right*hip_right-up*hip_down;
                            constexpr float half_radians=.008726646259971648f;
                            const float half_tan=.94f*std::tan(
                                std::clamp(camera_pose->fov_y_degrees,5.f,170.f)*
                                half_radians)*std::clamp(camera_aspect,.1f,1.f);
                            fit_depth+=std::hypot(hip_right,hip_down)/
                                std::max(half_tan,.01f);
                        }
                        const float sight_distance=iron_sights?
                            grip_profile->sight_eye_distance-view->recoil_back:
                            .58f-view->recoil_back;
                        auto const correction=viewport_detail::ads_viewmodel_reframe(
                            render_target,rear,std::nullopt,sight_distance,fit_depth);
                        if(correction.magnitude()<=1.e-5f)return;
                        mesh_world.elements[3][0]+=correction.x;
                        mesh_world.elements[3][1]+=correction.y;
                        mesh_world.elements[3][2]+=correction.z;
                        // CPU skin batches use an explicit origin, separate from the cube basis.
                        position={mesh_world.elements[3][0],mesh_world.elements[3][1],
                                  mesh_world.elements[3][2]};
                        cube.x=position.x;cube.y=position.y;cube.z=position.z;
                        viewport_detail::synchronize_skeletal_render_cube(
                            cube,mesh_world,object.size);
                        skeletal_frame.publish_sockets(object.node.id,rig.skeleton,pose,
                            rig.mesh_to_skeleton,mesh_world);
                        return;
                    }
                };
                // CPU XPBD cloth/hair follows native YCD/IK; near-view only.
                static const bool allow_secondary_motion=[] {
                    auto const* flag=std::getenv("NORTHSTARCPP_DISABLE_SECONDARY_MOTION");
                    return !flag ||flag[0]!='1';
                }();
                auto& secondary_playback=state->native_playback[object.node.id];
                bool const authored_hair=authored_hair_entities.count(object.node.id)!=0;
                if(authored_hair!=secondary_playback.secondary_authored_hair) {
                    secondary_playback.secondary_motion.reset();
                    secondary_playback.secondary_world_valid=false;
                    secondary_playback.secondary_authored_hair=authored_hair;
                }
                bool const focused_secondary=authored_hair||localPawn(object)||static_cast<int>(i)==selected;
                bool const crowd_secondary=crowd_cpu_secondary&&secondary_ms_remaining>0.&&
                    secondary_playback.secondary_cost_ms<=secondary_ms_remaining;
                bool const soft_visible=allow_secondary_motion &&
                    !fps_arms &&camera_pose &&(focused_secondary||crowd_secondary||(qa_legacy_secondary&&qa_legacy_secondary_remaining>0)) &&
                    character_secondary_motion_candidate(found->second) &&
                    (position-camera_pose->position).magnitude()<12.f;
                if(soft_visible&&qa_legacy_secondary_remaining)--qa_legacy_secondary_remaining;
                if(!soft_visible&&secondary_playback.secondary_motion.active()){
                    secondary_playback.secondary_motion.reset();
                    secondary_playback.secondary_world_valid=false;
                }

                auto apply_secondary_motion=[&](float elapsed) {
                    auto const soft_start=RenderClock::now();
                    auto& soft=secondary_playback.secondary_motion;
                    if(!soft.active()) {
                        CharacterSecondaryMotionConfig soft_config;
                        if(auto const* flag=std::getenv("NORTHSTARCPP_ENABLE_XPBD_CLOTH"))
                            soft_config.xpbd=flag[0]=='1';
                        if(auto const* flag=std::getenv("NORTHSTARCPP_ENABLE_XPBD_BENDING"))
                            soft_config.bend_distances=flag[0]=='1';
                        if(auto const* flag=std::getenv("NORTHSTARCPP_ENABLE_XPBD_COLORED"))
                            soft_config.colored_constraints=soft_config.xpbd&&flag[0]=='1';
                        if(auto const* flag=std::getenv("NORTHSTARCPP_ENABLE_XPBD_PARALLEL"))
                            soft_config.parallel_constraints=soft_config.colored_constraints&&flag[0]=='1';
                        if(auto const* flag=std::getenv("NORTHSTARCPP_ENABLE_CLOTH_SIM_MESH"))
                            if(soft_config.xpbd&&flag[0]=='1')soft_config.simulation_cell_size=.035f;
                        if(authored_hair) {
                            soft_config.cloth=false;
                            soft_config.hair=true;
                            soft_config.hair_card_roots=true;
                            soft_config.gravity=9.81f;
                            soft_config.damping=.94f;
                            soft_config.follow=.10f;
                            soft_config.wind=0.f;
                            soft_config.max_displacement=.18f;
                            soft_config.iterations=5;
                            soft_config.xpbd=true;
                            soft_config.bend_distances=true;
                            soft_config.body_collision=true;
                            soft_config.self_collision=false;
                            soft_config.colored_constraints=false;
                            soft_config.parallel_constraints=false;
                            soft_config.simulation_cell_size=0.f;
                        }
                        soft.initialize(secondary_playback.cpu_mesh,soft_config);
                        if(soft.active()) {
                            const auto stats=soft.stats();
                            northstarcpp::diagnostics::console::logf(
                                "[INFO] [engine.character.softbody] entity=%llu hair=%zu cloth=%zu springs=%zu xpbd=%d bending=%d colors=%zu colored=%d parallel=%d shared=%d sim_vertices=%zu sim_edges=%zu\n",
                                static_cast<unsigned long long>(object.node.id),
                                stats.hair_vertices,stats.cloth_vertices,stats.edges,int(soft_config.xpbd),int(soft_config.bend_distances),stats.stretch_colors,int(soft_config.colored_constraints),int(soft_config.parallel_constraints),int(stats.archetype_reused),stats.simulation_vertices,stats.simulation_edges);
                        }
                    }
                    if(!soft.active())return;
                    // Particle histories use model space. Rebase them through
                    // the actual actor frame so translation and turns retain
                    // world-space inertia. Matrices use row-vector ordering.
                    math::float4x4 world_to_model,previous_to_current_model;
                    if(!world_to_model.try_invert(mesh_world)) {
                        soft.reset();
                        secondary_playback.secondary_world_valid=false;
                        return;
                    }
                    Vector3 const current_world{mesh_world.elements[3][0],
                        mesh_world.elements[3][1],mesh_world.elements[3][2]};
                    Vector3 traveled{0.f,0.f,0.f};
                    float frame_translation=0.f,frame_turn=0.f;
                    math::float4x4 const* frame_transport=nullptr;
                    if(secondary_playback.secondary_world_valid) {
                        auto const world_traveled=current_world-secondary_playback.secondary_previous_world;
                        frame_translation=world_traveled.magnitude();
                        auto const local_traveled=world_to_model.transform_direction(
                            math::float3{world_traveled.x,world_traveled.y,world_traveled.z});
                        traveled={local_traveled.x,local_traveled.y,local_traveled.z};
                        previous_to_current_model=secondary_playback.secondary_previous_model_world*world_to_model;
                        frame_transport=&previous_to_current_model;
                        float const trace=previous_to_current_model.elements[0][0]+
                            previous_to_current_model.elements[1][1]+
                            previous_to_current_model.elements[2][2];
                        frame_turn=std::acos(std::clamp((trace-1.f)*.5f,-1.f,1.f));
                    }
                    // Pose-matched body colliders are constructed from the
                    // SAME post-IK mesh-space YCD palette as this garment.
                    // This prevents physical cloth from passing through a
                    // torso after the skeleton bends or turns.
                    auto const capsules=character_animated_body_capsules(
                        rig.skeleton,secondary_playback.mesh_space_palette,
                        rig.mesh_to_skeleton,authored_hair);
                    soft.step(secondary_playback.cpu_mesh,elapsed,traveled,
                              capsules,frame_transport);
                    secondary_playback.secondary_previous_world=current_world;
                    secondary_playback.secondary_previous_model_world=mesh_world;
                    secondary_playback.secondary_world_valid=true;
                    double const ms=std::chrono::duration<double,std::milli>(RenderClock::now()-soft_start).count();
                    secondary_playback.secondary_cost_ms=ms;
                    secondary_ms_remaining-=ms;
                    static const bool qa_hair_physics=
                        std::getenv("NORTHSTARCPP_QA_HAIR_PHYSICS")!=nullptr;
                    if(qa_hair_physics&&authored_hair) {
                        auto const stats=soft.stats();
                        ++secondary_playback.secondary_qa_frames;
                        secondary_playback.secondary_qa_elapsed+=elapsed;
                        northstarcpp::diagnostics::console::logf(
                            "[QA] [engine.character.hair] entity=%llu frame=%zu time=%.6f dt=%.6f hair=%zu cards=%zu roots=%zu tips=%zu fallback=%zu root_error=%.9f max_offset=%.6f tip_max=%.6f tip_rms=%.6f tip_speed=%.6f contacts=%zu penetration=%.9f capsules=%zu motion=%.6f turn=%.6f cost_ms=%.3f card_fallbacks=%zu reset_vertices=%zu orientation_corrections=%zu orientation_fallbacks=%zu strain_guard_hits=%zu max_edge_error=%.6f\n",
                            static_cast<unsigned long long>(object.node.id),
                            secondary_playback.secondary_qa_frames,
                            secondary_playback.secondary_qa_elapsed,elapsed,
                            stats.hair_vertices,stats.hair_cards,stats.hair_root_vertices,
                            stats.hair_tip_vertices,stats.hair_fallback_vertices,
                            stats.hair_root_max_error,stats.hair_max_offset,
                            stats.hair_tip_max_offset,stats.hair_tip_rms_offset,
                            stats.hair_tip_max_relative_speed,stats.hair_body_contacts,
                            stats.hair_max_capsule_penetration,capsules.size(),
                            frame_translation,frame_turn,ms,
                            stats.hair_card_fallbacks,stats.hair_reset_vertices,
                            stats.orientation_corrections,stats.orientation_fallbacks,
                            stats.strain_guard_hits,stats.max_relative_edge_error);
                    }
                };
                // Shared eligibility predicate for the ordinary and retained
                // skin paths. Never fall back to unskinned YDD triangles.
                auto gpu_skin_compatible=[&]() {
                    if(soft_visible || advanced_deformation)return false;
                    if(std::getenv("NORTHSTARCPP_FORCE_CPU_SKIN"))return false;
                    if(!state->skinned_material_api ||
                       rig.weights.size()!=found->second.vertices.size() ||
                       found->second.sections.empty() ||
                       skin_batches.draw_count()+found->second.sections.size()>
                           NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES)
                        return false;
                    if(rig.skeleton.joints.size()>NORTHSTARCPP_SKIN_MAX_JOINTS) {
                        if(fps_skin_mask)return false;
                        if(!rig.compact_skin_attempted) {
                            rig.compact_skin_sections=deformation::compact_skin_sections(
                                found->second,rig.weights,rig.skeleton.joints.size());
                            rig.compact_skin_attempted=true;
                        }
                        if(!rig.compact_skin_sections)return false;
                    }
                    for(auto const& section:found->second.sections) {
                        auto const& ref=has_material ?
                            *material_ref : section.material_reference;
                        auto material=state->cached_materials.find(ref);
                        if(ref.empty() ||material==state->cached_materials.end() ||
                           !material->second.graph_shader_defines.empty() ||
                           material->second.blend_mode!=0 ||
                           material->second.opacity!=1.f)
                            return false;
                    }
                    return true;
                };
                auto& play=state->native_playback[object.node.id];
                bool qa_skin_attempted_this_frame=false;
                bool qa_skin_trace_this_frame=false;
                auto submit_resident=[&]() -> bool {
                    // Diagnostics only: observe the completed pose without
                    // calling either eligibility predicate an extra time.
                    if(qa_render_breakdown && !qa_skin_attempted_this_frame) {
                        qa_skin_attempted_this_frame=true;
                        const auto qa_frame=++play.skin_eligibility_qa_frames;
                        qa_skin_trace_this_frame=qa_frame==1 || qa_frame%120==0;
                        if(qa_skin_trace_this_frame) {
                            auto const& source=found->second;
                            const auto provider=state->module->provider();
                            std::fprintf(stderr,
                                "[QA] [render.skin_eligibility] entity=%llu eligible_frame=%llu asset='%s' provider='%s'"
                                " vertices=%zu indices=%zu sections=%zu weights=%zu joints=%zu palette=%zu"
                                " skin_api=%u resident_api=%u resident_skin_api=%u backend_failed=%u"
                                " experimental_resident=%u disable_resident_skin=%u force_cpu=%u"
                                " advanced=%u soft_visible=%u fps_mask=%u picking=%u ragdoll=%u material_override=%u"
                                " weights_match=%u palette_match=%u sections_empty=%u"
                                " skin_batches=%zu batch_overflow=%u joints_exceed=%u compact_attempted=%u compact_ready=%u\n",
                                static_cast<unsigned long long>(object.node.id),
                                static_cast<unsigned long long>(qa_frame),resource_path.c_str(),provider.c_str(),
                                source.vertices.size(),source.indices.size(),source.sections.size(),
                                rig.weights.size(),rig.skeleton.joints.size(),play.mesh_space_palette.size(),
                                unsigned(bool(state->skinned_material_api)),unsigned(bool(resident_api)),
                                unsigned(bool(resident_skin_api)),unsigned(state->resident_backend_failed),
                                unsigned(std::getenv("NORTHSTARCPP_EXPERIMENTAL_VULKAN_DEFORMATION")!=nullptr),
                                unsigned(std::getenv("NORTHSTARCPP_DISABLE_RESIDENT_SKIN")!=nullptr),
                                unsigned(std::getenv("NORTHSTARCPP_FORCE_CPU_SKIN")!=nullptr),
                                unsigned(advanced_deformation),unsigned(soft_visible),unsigned(bool(fps_skin_mask)),
                                unsigned(collect_pick),unsigned(play.ragdoll.active()),unsigned(has_material),
                                unsigned(rig.weights.size()==source.vertices.size()),
                                unsigned(play.mesh_space_palette.size()==rig.skeleton.joints.size()),
                                unsigned(source.sections.empty()),static_cast<std::size_t>(skin_batches.draw_count()),
                                unsigned(skin_batches.draw_count()+source.sections.size()>NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES),
                                unsigned(rig.skeleton.joints.size()>NORTHSTARCPP_SKIN_MAX_JOINTS),
                                unsigned(rig.compact_skin_attempted),unsigned(bool(rig.compact_skin_sections)));
                            std::size_t section_index=0,gpu_blocked=0,resident_blocked=0;
                            for(auto const& section:source.sections) {
                                auto const& effective_ref=has_material?*material_ref:section.material_reference;
                                const auto gpu_mat=state->cached_materials.find(effective_ref);
                                const auto resident_mat=state->cached_materials.find(section.material_reference);
                                const bool gpu_found=gpu_mat!=state->cached_materials.end();
                                const bool resident_found=resident_mat!=state->cached_materials.end();
                                const bool wetness=resident_found && resident_mat->second.shading_model==5u &&
                                    resident_mat->second.blend_mode==2u && !advanced_deformation &&
                                    (provider=="Direct3D 11" || provider=="d3d12" || provider=="vulkan");
                                const bool gpu_block=effective_ref.empty() || !gpu_found ||
                                    !gpu_mat->second.graph_shader_defines.empty() || gpu_mat->second.blend_mode!=0 ||
                                    gpu_mat->second.opacity!=1.f;
                                const bool resident_block=!resident_found ||
                                    !resident_mat->second.graph_shader_defines.empty() || resident_mat->second.opacity!=1.f ||
                                    (resident_mat->second.blend_mode>(advanced_deformation?0u:1u) && !wetness);
                                gpu_blocked+=gpu_block;resident_blocked+=resident_block;
                                std::fprintf(stderr,
                                    "[QA] [render.skin_section] entity=%llu section=%zu name='%s' indices=%zu"
                                    " effective='%s' present=%u blend=%d opacity=%.6f graph=%u gpu_block=%u"
                                    " source='%s' resident_present=%u resident_blend=%d resident_opacity=%.6f"
                                    " resident_graph=%u resident_wetness=%u resident_block=%u\n",
                                    static_cast<unsigned long long>(object.node.id),section_index++,section.name.c_str(),
                                    static_cast<std::size_t>(section.index_count),effective_ref.c_str(),unsigned(gpu_found),
                                    gpu_found?int(gpu_mat->second.blend_mode):-1,gpu_found?gpu_mat->second.opacity:-1.f,
                                    unsigned(gpu_found && !gpu_mat->second.graph_shader_defines.empty()),unsigned(gpu_block),
                                    section.material_reference.c_str(),unsigned(resident_found),
                                    resident_found?int(resident_mat->second.blend_mode):-1,
                                    resident_found?resident_mat->second.opacity:-1.f,
                                    unsigned(resident_found && !resident_mat->second.graph_shader_defines.empty()),
                                    unsigned(wetness),unsigned(resident_block));
                            }
                            std::fprintf(stderr,
                                "[QA] [render.skin_material_summary] entity=%llu sections=%zu gpu_blocked=%zu resident_blocked=%zu\n",
                                static_cast<unsigned long long>(object.node.id),source.sections.size(),gpu_blocked,resident_blocked);
                        }
                    }
                    if(!resident_api || state->resident_backend_failed ||
                       (!advanced_deformation&&!resident_skin_api) || soft_visible || fps_skin_mask ||
                       collect_pick || play.ragdoll.active() || has_material ||
                       std::getenv("NORTHSTARCPP_FORCE_CPU_SKIN"))return false;
                    auto const& source=found->second;
                    if(source.sections.empty()||rig.weights.size()!=source.vertices.size()||
                       play.mesh_space_palette.size()!=rig.skeleton.joints.size())return false;
                    bool resident_wetness=false;
                    for(auto const& sec:source.sections){
                        auto mat=state->cached_materials.find(sec.material_reference);
                        if(mat==state->cached_materials.end()||
                           !mat->second.graph_shader_defines.empty()||
                           mat->second.opacity!=1.f)return false;
                        const bool wetness=mat->second.shading_model==5u&&mat->second.blend_mode==2u&&
                            !advanced_deformation&&(state->module->provider()=="Direct3D 11"||
                            state->module->provider()=="d3d12"||state->module->provider()=="vulkan");
                        if(mat->second.blend_mode>(advanced_deformation?0u:1u)&&!wetness)return false;
                        resident_wetness|=wetness;
                    }
                    try {
                        bool gpu_cloth=gpu_cloth_api&&!resident_wetness&&!advanced_deformation&&!rig.resident_cloth_unavailable&&
                            character_secondary_motion_candidate(source);
                        CharacterGpuClothTopology cloth_topology;
                        std::size_t cloth_source_particles=0;
                        if(gpu_cloth&&(!rig.resident_cloth_mesh_key||
                           !resident_api->has_mesh(state->renderer,rig.resident_cloth_mesh_key))){
                            CharacterSecondaryMotion cooker;
                            CharacterSecondaryMotionConfig config;
                            config.hair=false;config.xpbd=true;config.simulation_cell_size=.035f;
                            config.bend_distances=std::getenv("NORTHSTARCPP_EXPERIMENTAL_GPU_CLOTH_BEND")!=nullptr;
                            cooker.initialize(source,config);
                            cloth_source_particles=cooker.stats().cloth_vertices;
                            cloth_topology=cooker.gpu_cloth_topology();
                            if(cloth_topology.groups.empty()||cloth_topology.edges.empty()){
                                rig.resident_cloth_unavailable=true;gpu_cloth=false;
                            }
                        }
                        auto& mesh_key=gpu_cloth?rig.resident_cloth_mesh_key:
                            advanced_deformation?rig.resident_mesh_key:rig.resident_skin_mesh_key;
                        if(!mesh_key)mesh_key=state->next_resident_mesh_key++;
                        if(!resident_api->has_mesh(state->renderer,mesh_key)){
                            std::vector<NorthStarSkinMaterialVertex> vertices(source.vertices.size());
                            for(size_t j=0;j<vertices.size();++j){
                                auto const& v=source.vertices[j];auto& o=vertices[j];auto const& w=rig.weights[j];
                                o={};o.x=v.position.x;o.y=v.position.y;o.z=v.position.z;
                                o.nx=v.normal.x;o.ny=v.normal.y;o.nz=v.normal.z;o.u=v.u;o.v=v.v;
                                for(unsigned k=0;k<8;++k){o.joints[k]=w.joints[k];o.weights[k]=w.weights[k];}
                            }
                            if(!advanced_deformation){
                                std::vector<NorthStarResidentSkinSection> sections;
                                std::size_t masked=0;
                                for(auto const& sec:source.sections){
                                    auto const& mat=state->cached_materials.at(sec.material_reference);
                                    NorthStarResidentSkinSection d{};
                                    d.first_index=uint32_t(sec.first_index);d.index_count=uint32_t(sec.index_count);
                                    d.material.material=viewport_detail::material_batch(mat);
                                    d.material.blend_mode=mat.blend_mode;d.material.alpha_cutoff=mat.alpha_cutoff;
                                    d.material.opacity=mat.opacity;masked+=mat.blend_mode==1;
                                    sections.push_back(d);
                                }
                                NorthStarResidentSkinMesh mesh{};
                                mesh.mesh_key=mesh_key;mesh.vertices=vertices.data();mesh.vertex_count=uint32_t(vertices.size());
                                mesh.joint_count=uint32_t(rig.skeleton.joints.size());mesh.indices=source.indices.data();mesh.index_count=uint32_t(source.indices.size());
                                mesh.sections=sections.data();mesh.section_count=uint32_t(sections.size());
                                if(gpu_cloth){
                                    std::vector<NorthStarDeformSection> plain;
                                    for(auto const& d:sections)plain.push_back({d.first_index,d.index_count,d.material.material});
                                    auto const& t=cloth_topology;
                                    NorthStarGpuClothMesh c{};
                                    auto& m=c.topology;
                                    m.mesh_key=mesh_key;m.vertices=mesh.vertices;m.vertex_count=mesh.vertex_count;m.joint_count=mesh.joint_count;
                                    m.indices=mesh.indices;m.index_count=mesh.index_count;m.sections=plain.data();m.section_count=mesh.section_count;
                                    m.groups=t.groups.data();m.group_count=uint32_t(t.groups.size());m.members=t.members.data();m.member_count=uint32_t(t.members.size());
                                    m.edges=t.edges.data();m.edge_count=uint32_t(t.edges.size());m.colors=t.colors.data();m.color_count=uint32_t(t.colors.size());
                                    m.vertex_group=t.vertex_group.data();m.adjacency=t.adjacency.data();m.faces=t.faces.data();m.face_count=uint32_t(t.faces.size());
                                    m.triangles=t.triangles.data();m.triangle_count=uint32_t(t.triangles.size());
                                    c.mobility=t.mobility.data();c.materials=sections.data();
                                    c.max_offset=.015f;c.compliance=1.e-7f;c.gravity=6.f;c.damping=.94f;c.follow=.13f;c.iterations=4;
                                    if(!gpu_cloth_api->register_mesh(state->renderer,&c))
                                        throw state->module->error("Register GPU XPBD");
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.character.gpu_cloth] mesh=%llu source_particles=%zu particles=%u edges=%u colors=%u masked=%zu\n",
                                        static_cast<unsigned long long>(mesh_key),cloth_source_particles,m.group_count,m.edge_count,m.color_count,masked);
                                }else{
                                    if(!resident_skin_api->register_mesh(state->renderer,&mesh))
                                        throw state->module->error("Register indexed GPU skin");
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.character.resident_skin] mesh=%llu vertices=%u indices=%u sections=%u masked=%zu\n",
                                        static_cast<unsigned long long>(mesh.mesh_key),mesh.vertex_count,mesh.index_count,mesh.section_count,masked);
                                }
                            }else{
                            if(!rig.garment_corrective)
                                rig.garment_corrective=std::make_unique<deformation::GarmentCorrective>(source);
                            auto topo=rig.garment_corrective->gpu_topology();
                            if(topo.groups.empty()||topo.edges.empty())return false;
                            std::vector<NorthStarDeformSection> sections;
                            for(auto const& sec:source.sections)sections.push_back({
                                uint32_t(sec.first_index),uint32_t(sec.index_count),
                                viewport_detail::material_batch(state->cached_materials.at(sec.material_reference))});
                            std::vector<NorthStarDeformRange> groups,colors,adj;
                            for(auto v:topo.groups)groups.push_back({v.start,v.count});
                            for(auto v:topo.colors)colors.push_back({v.start,v.count});
                            for(auto v:topo.adjacency)adj.push_back({v.start,v.count});
                            std::vector<NorthStarDeformEdge> edges;for(auto v:topo.edges)edges.push_back({v.a,v.b,v.rest,0});
                            std::vector<NorthStarDeformTriangle> triangles;for(auto v:topo.triangles)triangles.push_back({v[0],v[1],v[2],0});
                            NorthStarDeformMesh mesh{};
                            mesh.mesh_key=mesh_key;mesh.vertices=vertices.data();mesh.vertex_count=uint32_t(vertices.size());
                            mesh.joint_count=uint32_t(rig.skeleton.joints.size());
                            mesh.indices=source.indices.data();mesh.index_count=uint32_t(source.indices.size());
                            mesh.sections=sections.data();mesh.section_count=uint32_t(sections.size());
                            mesh.groups=groups.data();mesh.group_count=uint32_t(groups.size());
                            mesh.members=topo.members.data();mesh.member_count=uint32_t(topo.members.size());
                            mesh.edges=edges.data();mesh.edge_count=uint32_t(edges.size());
                            mesh.colors=colors.data();mesh.color_count=uint32_t(colors.size());
                            mesh.vertex_group=topo.vertex_group.data();mesh.adjacency=adj.data();
                            mesh.faces=topo.faces.data();mesh.face_count=uint32_t(topo.faces.size());
                            mesh.triangles=triangles.data();mesh.triangle_count=uint32_t(triangles.size());
                            if(!resident_api->register_mesh(state->renderer,&mesh))
                                throw state->module->error("Register resident character");
                            }
                        }
                        auto& palette=play.resident_palette_scratch;palette.clear();palette.reserve(play.mesh_space_palette.size()*16);
                        for(auto const& m:play.mesh_space_palette)for(auto const& row:m.elements)palette.insert(palette.end(),row,row+4);
                        NorthStarDeformPose pose{};
                        pose.mesh_key=mesh_key;pose.entity_id=object.node.id;
                        pose.palette=palette.data();pose.joint_count=uint32_t(play.mesh_space_palette.size());
                        for(unsigned row=0;row<4;++row)std::copy_n(mesh_world.elements[row],4,pose.world+row*4);
                        if(gpu_cloth){
                            NorthStarGpuClothPose cp{};cp.skin=pose;cp.dt=qa_cloth_fixed_dt?1.f/60.f:delta;
                            if(cloth_contact_api){
                                auto body=character_animated_body_capsules(rig.skeleton,play.mesh_space_palette,rig.mesh_to_skeleton);
                                std::array<NorthStarGpuClothCapsule,NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES> caps{};
                                if(body.size()>caps.size())throw std::length_error("Cloth capsule capacity");
                                for(size_t i=0;i<body.size();++i){
                                    auto const& b=body[i];caps[i]={{b.start.x,b.start.y,b.start.z},b.radius,{b.end.x,b.end.y,b.end.z},.006f};
                                }
                                NorthStarGpuClothContactPose contact{cp,caps.data(),uint32_t(body.size())};
                                if(!cloth_contact_api->submit_pose(state->renderer,&contact))
                                    throw state->module->error("Submit GPU XPBD capsule pose");
                            }else if(!gpu_cloth_api->submit_pose(state->renderer,&cp))
                                throw state->module->error("Submit GPU XPBD pose");
                        }else if(!resident_api->submit_pose(state->renderer,&pose))
                            throw state->module->error("Submit resident character pose");
                        if(!play.advanced_deformation_reported){
                            northstarcpp::diagnostics::console::logf(
                                "[INFO] [engine.character.deformation] entity=%llu path=%s\n",
                                static_cast<unsigned long long>(object.node.id),gpu_cloth?"GPU_XPBD":"GPU_RESIDENT");
                            play.advanced_deformation_reported=true;
                        }
                        return true;
                    }catch(std::exception const& e){
                        state->resident_backend_failed=true;
                        northstarcpp::diagnostics::console::logf(
                            "[WARN] [engine.character.deformation] GPU resident fallback: %s\n",e.what());
                        return false;
                    }
                };

                auto update_cpu_skin=[&] {
                    skin_native_mesh_cpu_into(play.cpu_mesh,found->second,
                        rig.skeleton,rig.weights,play.mesh_space_palette,
                        fps_skin_mask);
                    if(advanced_deformation && !play.ragdoll.active()) {
                        if(!rig.garment_corrective)
                            rig.garment_corrective=std::make_unique<deformation::GarmentCorrective>(found->second);
                        auto const stats=rig.garment_corrective->apply(play.cpu_mesh);
                        if(!play.advanced_deformation_reported) {
                            northstarcpp::diagnostics::console::logf(
                                "[INFO] [engine.character.deformation] entity=%llu path=CPU_REFERENCE moved=%zu max_offset_m=%.6f\n",
                                static_cast<unsigned long long>(object.node.id),
                                stats.moved_vertices,stats.max_displacement);
                            play.advanced_deformation_reported=true;
                        }
                    }
                    if(soft_visible)apply_secondary_motion(delta);
                    else {
                        play.secondary_motion.reset();
                        play.secondary_world_valid=false;
                    }
                    selected_mesh=&play.cpu_mesh;
                };
                if(play.mesh_source!=resource_path) {
                    // Two appearances sharing the native rig retain the
                    // same YCD time, AnimationGraph state and IK pose.
                    bool same_rig_appearance=false;
                    // The FIRST equip (baseline YDD -> composed YDD) must
                    // preserve the existing pose too. Compare actual bind
                    // rigs; virtual path prefixes alone are insufficient.
                    if(auto previous=state->cached_native_skins.find(
                           play.mesh_source);
                       previous!=state->cached_native_skins.end())
                        same_rig_appearance=compatible_appearance_skeletons(
                            previous->second.skeleton,
                            previous->second.mesh_to_skeleton,
                            rig.skeleton,rig.mesh_to_skeleton);
                    play.mesh_source=resource_path;
                    play.secondary_motion.reset();
                    play.secondary_world_valid=false;
                    play.cpu_mesh=MeshAsset{};
                    play.deformation_palette.clear();
                    play.advanced_deformation_reported=false;
                    play.mesh_space_palette.clear();
                    if(!same_rig_appearance) {
                    play.npc_position_valid=false;
                    play.npc_pose_reported=false;
                    play.npc_last_native_clip.clear();
                    play.npc_smoothed_speed=0.f;
                    play.npc_gait_phase=0.f;
                    play.pose.reset();
                    play.pose_ready=false;
                    play.base_pose.clear();
                    play.transition_pose.clear();
                    play.reload_locomotion_reference.clear();
                    play.reload_locomotion_seconds=0.f;
                    play.reload_locomotion_snapshot.clear();
                    play.reload_locomotion_pose.reset();
                    play.reload_composed_locals.clear();
                    play.reload_composed_keys.clear();
                    play.transition_seconds=0.f;
                    play.phase_match_source.clear();
                    play.phase_match_source_seconds=0.f;
                    play.phase_match_pending=false;
                    play.mesh_space_palette.clear();
                    play.graph.reset();
                    play.procedural_ik.reset();
                    play.grounded.reset();
                    play.lookat.reset();
                    play.lookat_cache.clear();
                    play.grounded_foot_cache.clear();
                    play.grounded_body_cache.clear();
                    play.grounded_physics_source=nullptr;
                    play.grounded_ignore_index=static_cast<std::size_t>(-1);
                    play.visual_root_valid=false;
                    play.procedural_ik_definitions.clear();
                    play.graph_path.clear();
                    play.graph_references.clear();
                    play.graph_bound_refs.clear();
                    play.cpu_mesh=MeshAsset{};
                    }
                }
                if(!graph_mode && animation!=animation_bindings.end() &&
                   play.clip_reference!=animation->second) {
                    // The outgoing pre-IK pose is the source of a transition;
                    // never interpolate through the bind/T-pose.
                    if(play.pose_ready && !play.base_pose.empty())
                        play.transition_pose=play.base_pose;
                    else play.transition_pose.clear();
                    play.transition_seconds=0.f;
                    // Store the last complete locomotion skeleton for initial
                    // reloads and transiently unloaded base clips. Never use
                    // the action's malformed positions as its own fallback.
                    if(animation->second.find("@p-reload")!=std::string::npos)
                        play.reload_locomotion_snapshot=play.base_pose;
                    else play.reload_locomotion_snapshot.clear();
                    // Preserve the preceding locomotion timeline for upper-body
                    // reloads. The action clip cannot replace the standing/walking
                    // lower-body pose or redefine capsule height.
                    if(!play.clip_reference.empty() &&
                       play.clip_reference.find("@p-reload")==std::string::npos) {
                        play.reload_locomotion_reference=play.clip_reference;
                        play.reload_locomotion_seconds=play.seconds;
                    }
                    play.phase_match_source=play.clip_reference;
                    play.phase_match_source_seconds=play.seconds;
                    play.phase_match_pending=true;
                    play.clip_reference=std::string(animation->second);
                    play.visual_root_valid=false;
                    play.seconds=0.f;
                } else if(!graph_mode) {
                    auto const override=state->script_animation_overrides.find(object.node.id);
                    auto const rate=override==state->script_animation_overrides.end() ?
                        1.f : override->second.playback_rate;
                    play.seconds+=delta*rate;
                }
                try {
                    auto const& ref=play.clip_reference;
                    SkeletalClip const* selected_clip=nullptr;
                    if(graph_mode) {
                        if(!play.graph ||
                           std::string_view(play.graph_path)!=graph_binding->second) {
                            auto const asset_path=std::string(graph_binding->second);
                            auto definition=load_animation_graph(
                                *state->project_assets,asset_path);
                            auto references=definition.references();
                            auto graph=std::make_unique<AnimationGraphInstance>(
                                rig.skeleton,std::move(definition));
                            play.graph=std::move(graph);
                            play.visual_root_valid=false;
                            play.graph_path=asset_path;
                            play.graph_references=std::move(references);
                            play.graph_bound_refs.clear();
                        }
                        if(!rig.graph_loader)
                            rig.graph_loader=std::make_unique<AsyncYcdClipLoader>(
                                *state->project_assets,
                                std::make_shared<Skeleton const>(rig.skeleton),2);
                        for(auto const& reference:play.graph_references)
                            rig.graph_loader->request(reference);
                        rig.graph_loader->poll();
                        for(auto const& reference:play.graph_references) {
                            auto resident=rig.graph_loader->find(reference);
                            if(resident &&
                               play.graph_bound_refs.insert(reference).second)
                                play.graph->bind_clip(reference,std::move(resident));
                            auto const error=rig.graph_loader->error(reference);
                            if(!error.empty() &&
                               rig.invalid_clips.insert(reference).second)
                                northstarcpp::diagnostics::console::logf(
                                    "[WARN] [engine.animation] async YCD %s: %s\n",
                                    reference.c_str(),error.c_str());
                        }
                        if(auto params=skeletal_frame.graph_parameters.find(
                            object.node.id);params!=skeletal_frame.graph_parameters.end())
                            for(auto const& [name,value]:params->second)
                                play.graph->set_parameter(name,value);
                    } else if(!procedural_npc) {
                        auto const at=ref.rfind('@');
                        if(at==std::string::npos || at<4 || at+1>=ref.size() ||
                           ref.find("..")!=std::string::npos ||
                           ref.find('\\')!=std::string::npos ||
                           ref.find(':')!=std::string::npos ||
                           ref.find('\0')!=std::string::npos ||
                           ref.substr(at-4,4)!=".ycd")
                            throw std::invalid_argument(
                                "Invalid native YCD clip reference");
                        if(!rig.invalid_clips.count(ref)) {
                            auto clip=rig.clips.find(ref);
                            if(clip==rig.clips.end()) {
                                auto const t_clip=std::chrono::steady_clock::now();
                                auto loaded=load_skeletal_clips(
                                    *state->project_assets,ref.substr(0,at),
                                    {ref.substr(at+1)},rig.skeleton);
                                auto const elapsed=std::chrono::duration_cast<
                                    std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now()-t_clip).count();
                                if(elapsed>100)northstarcpp::diagnostics::console::logf(
                                    "[PERF] [engine.animation] ycd %s %lld ms\n",
                                    ref.c_str(),static_cast<long long>(elapsed));
                                // Import metadata alongside each direct YCD clip.
                                // Malformed optional contact markup must not
                                // prevent the actual character from animating.
                                try {
                                    viewport_detail::load_foot_contact_sidecar(
                                        *state->project_assets,ref,loaded.front());
                                } catch(std::exception const& error) {
                                    northstarcpp::diagnostics::console::logf(
                                        "[WARN] [engine.animation.foot] %s: %s\n",
                                        ref.c_str(),error.what());
                                }
                                clip=rig.clips.emplace(
                                    ref,std::move(loaded.front())).first;
                            }
                            selected_clip=&clip->second;
                        }
                    }
                    if(!graph_mode &&selected_clip &&
                       play.phase_match_pending) {
                        play.phase_match_pending=false;
                        const auto previous=rig.clips.find(play.phase_match_source);
                        if(previous!=rig.clips.end() &&previous->second.loop &&
                           previous->second.sample_rate>1.f &&
                           previous->second.frames>2 &&
                           selected_clip->loop &&
                           viewport_detail::repeating_gait_clip(
                               play.phase_match_source) &&
                           viewport_detail::repeating_gait_clip(ref) &&
                           play.transition_pose.size()==rig.skeleton.joints.size()) {
                            const float old_period=float(previous->second.frames-1)/
                                previous->second.sample_rate;
                            if(std::isfinite(old_period) &&old_period>.001f) {
                                const float normalized=std::fmod(
                                    play.phase_match_source_seconds,old_period)/
                                    old_period;
                                play.seconds=viewport_detail::matched_locomotion_start(
                                    rig.skeleton,*selected_clip,
                                    play.transition_pose,normalized);
                                if(std::getenv("NORTHSTARCPP_QA_ANIMATION_PHASE"))
                                    northstarcpp::diagnostics::console::logf(
                                        "[QA] [engine.animation.phase] entity=%llu"
                                        " previous=%s next=%s start_s=%.4f"
                                        " previous_phase=%.4f\n",
                                        static_cast<unsigned long long>(
                                            object.node.id),
                                        play.phase_match_source.c_str(),
                                        ref.c_str(),play.seconds,normalized);
                            }
                        }
                        play.phase_match_source.clear();
                    }
                    // Fixed direct-YCD time only in the explicit photometric QA fixture.
                    if(!graph_mode && !procedural_npc && selected_clip &&
                       std::getenv("NORTHSTARCPP_QA_CHARACTER_SHADING") &&
                       std::getenv("NORTHSTARCPP_QA_FIXED_CHARACTER_POSE"))
                        play.seconds=.25f;
                    if(graph_mode || selected_clip || procedural_npc) {
                        if(selected_clip && selected_clip->joints.empty())
                            throw std::runtime_error(
                                "YCD clip has no animated skeletal joints");
                        if(!play.pose)
                            play.pose=std::make_unique<SkeletonPose>(rig.skeleton);
                        auto& pose=*play.pose;
                        mesh_world.identity();
                        for(unsigned row=0;row<3;++row)
                            for(unsigned col=0;col<3;++col)
                                mesh_world.elements[row][col]=
                                    cube.rotation[col*3+row]*object.size;
                        mesh_world.elements[3][0]=position.x;
                        mesh_world.elements[3][1]=position.y;
                        mesh_world.elements[3][2]=position.z;
                        // One authored forward conversion for body, skin and sockets.
                        mesh_world=rig.presentation_basis*mesh_world;
                        if(play.getup_active) {
                            // Present the animation at the actual fallen
                            // position, not the old frozen Pawn location.
                            // Delta stays invariant under World Origin Rebase.
                            mesh_world.elements[3][0]+=
                                play.getup_target_feet.x-play.getup_pawn_origin.x;
                            mesh_world.elements[3][1]+=
                                play.getup_target_feet.y-play.getup_pawn_origin.y;
                            mesh_world.elements[3][2]+=
                                play.getup_target_feet.z-play.getup_pawn_origin.z;
                        }
                         // Keep CPU-staged triangles in exactly the same world
                         // basis as GPU skin and published hand sockets.
                         viewport_detail::synchronize_skeletal_render_cube(
                             cube,mesh_world,object.size);
                        std::optional<viewport_detail::GripView> grip;
                        // A keyed two-hand reload already animates the grip.
                        // IK is presentation-only and must never replace its
                        // authored wrist motion; sockets remain evaluated.
                        const bool animation_owns_hands=selected_clip &&
                            viewport_detail::authored_reload_controls_hands(
                                *selected_clip,rig.skeleton);
                        // The pistol dictionary has no animated arm joints;
                        // native two-hand reload IK replaces those bad tracks.
                        const bool original_reload=selected_clip &&
                            selected_clip->name=="p-reload" &&
                            !rig.original_pistol_reload_ref.empty() &&
                            rig.clips.count(rig.original_pistol_reload_ref)>0;
                        const bool character_reload=wants_grip && view &&
                            view->weapon_reload &&
                            !rig.original_pistol_reload_ref.empty() &&
                            rig.clips.count(rig.original_pistol_reload_ref)>0;
                        const bool body_reload=original_reload || character_reload;
                        if(character_reload) {
                            if(!play.original_pistol_reload_active) {
                                play.original_pistol_reload_seconds=0.f;
                                play.original_pistol_reload_active=true;
                                northstarcpp::diagnostics::console::logf(
                                    "[INFO] [engine.animation] character_body_reload entity=%llu"
                                    " model=%s source=%s\n",
                                    static_cast<unsigned long long>(object.node.id),
                                    resource_path.c_str(),
                                    rig.original_pistol_reload_ref.c_str());
                            } else
                                play.original_pistol_reload_seconds+=std::max(0.f,delta);
                        } else {
                            play.original_pistol_reload_active=false;
                            play.original_pistol_reload_seconds=0.f;
                        }
                        const bool procedural_reload=selected_clip &&
                            selected_clip->name=="p-reload" &&
                            !animation_owns_hands && !body_reload;
                        if(wants_grip && !animation_owns_hands && !body_reload &&
                            !procedural_reload) {
                            // TPS camera orbit must not rotate hand IK independently
                            // of the Pawn's actual visual body heading.
                            const float grip_yaw=viewport_detail::grip_facing_yaw(
                                fps_arms,camera_pose->yaw,mesh_world);
                            grip=viewport_detail::GripView{
                                grip_yaw,
                                fps_arms?camera_pose->pitch:0.f,
                                fps_arms,camera_pose->position,
                                fps_body?view->forward:.52f,
                                fps_body?view->drop:.24f,
                                fps_body?view->right:.12f};
                        }
                        // Original source-keyed pistol pose is authoritative
                        // for arm/finger placement. Non-ADS and TPS must not
                        // replace that pose with the old invented two-bone grip.
                        // ADS may still align sights with the moving camera,
                        // but must preserve original source finger animation.
                        const bool original_pistol_stance=wants_grip &&
                            !rig.original_pistol_aim_ref.empty() &&
                            !animation_owns_hands && !procedural_reload && !body_reload &&
                            // Ragdoll bypasses this layer at pose-evaluation time.
                            rig.clips.count(rig.original_pistol_aim_ref)>0;
                        if(original_pistol_stance) {
                            if(grip)grip->preserve_source_fingers=true;
                            if(!fps_arms || !view)
                                grip.reset();
                        }
                        if(grip && rig.weapon_grips) {
                            grip->aim_down_sights=view && view->aim_down_sights;
                            grip->recoil_back=view?view->recoil_back:0.f;
                            grip->recoil_arm=view?view->recoil_arm:0.f;
                            grip->finger_profile=grip_profile;
                        }
                        diagnostics::FrameProfileScope::measure_current(diagnostics::FrameStage::animation,[&] {
                            static SkeletalClip const graph_placeholder{};
                            auto const& source_clip=selected_clip?
                                *selected_clip:graph_placeholder;
                            const viewport_detail::PoseInput input{rig.skeleton,source_clip,
                                play.seconds,mesh_world,rig.mesh_to_skeleton,grip};
                            viewport_detail::GripResults results{};
                            if(graph_mode) {
                                if(!play.graph->ready())
                                    throw std::runtime_error(
                                        "Animation Graph awaiting required YCD clips");
                                play.graph->advance(delta);
                                play.graph->evaluate(pose);
                                play.base_pose=pose.local_transforms();
                                // Procedural IK runs between graph evaluation and grip IK.
                                for(auto const& event:play.graph->events())
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.animation] entity=%llu event=%s clip=%s\n",
                                        static_cast<unsigned long long>(object.node.id),
                                        event.name.c_str(),event.clip.c_str());
                            } else if(procedural_npc) {
                                float displacement=0.f;
                                if(play.npc_position_valid) {
                                    auto const previous=play.npc_previous_position;
                                    displacement=std::hypot(position.x-previous.x,
                                        position.z-previous.z);
                                }
                                play.npc_previous_position={position.x,position.y,position.z};
                                play.npc_position_valid=true;
                                // Teleports/stream-in do not advance gait or explode speed.
                                auto const speed=delta>1.e-5f && displacement<1.5f ?
                                    std::clamp(displacement/delta,0.f,4.f):0.f;
                                auto const blend=std::clamp(delta*9.f,0.f,1.f);
                                play.npc_smoothed_speed+=
                                    (speed-play.npc_smoothed_speed)*blend;
                                play.npc_gait_phase+=displacement<1.5f ?
                                    displacement*8.f:0.f;
                                viewport_detail::sample_npc_procedural_pose(
                                    rig.skeleton,pose,play.seconds,
                                    play.npc_gait_phase,play.npc_smoothed_speed);
                                play.base_pose=pose.local_transforms();
                            } else {
                                pose.sample(rig.skeleton,*selected_clip,play.seconds,false);
                                bool composed_reload=false;
                                // Overlay the action on the COMPLETE bone hierarchy.
                                // Imported pistol YCD positions are not authoritative
                                // bone lengths, even when there is no previous clip.
                                if(animation_owns_hands || procedural_reload || body_reload) {
                                    std::vector<JointTransform> const* locomotion=nullptr;
                                    SkeletalClip const* base_clip=nullptr;
                                    if(!play.reload_locomotion_reference.empty()) {
                                        auto base=rig.clips.find(
                                            play.reload_locomotion_reference);
                                        if(base!=rig.clips.end()) {
                                            base_clip=&base->second;
                                            if(!play.reload_locomotion_pose)
                                                play.reload_locomotion_pose=
                                                    std::make_unique<SkeletonPose>(
                                                        rig.skeleton);
                                            play.reload_locomotion_seconds+=
                                                std::max(0.f,delta);
                                            play.reload_locomotion_pose->sample(
                                                rig.skeleton,base->second,
                                                play.reload_locomotion_seconds,true);
                                            locomotion=&play.reload_locomotion_pose->
                                                local_transforms();
                                        }
                                    }
                                    if(character_reload && selected_clip) {
                                        // The humanoid's currently sampled
                                        // locomotion is the reload base. The
                                        // weapon entity's clip is independent.
                                        locomotion=&pose.local_transforms();
                                        base_clip=selected_clip;
                                    }
                                    // Startup / clip streaming: use the last
                                    // full skeleton, then canonical bind pose.
                                    if(!locomotion &&
                                       play.reload_locomotion_snapshot.size()==
                                           rig.skeleton.joints.size())
                                        locomotion=&play.reload_locomotion_snapshot;
                                    if(!locomotion) {
                                        if(!play.reload_locomotion_pose)
                                            play.reload_locomotion_pose=
                                                std::make_unique<SkeletonPose>(
                                                    rig.skeleton);
                                        locomotion=&play.reload_locomotion_pose->
                                            local_transforms();
                                    }
                                    if(procedural_reload) {
                                        if(play.seconds<=delta+1.e-4f && delta>0.f)
                                            northstarcpp::diagnostics::console::logf(
                                                "[INFO] [engine.animation] entity=%llu"
                                                " action=p-reload source=weapon-only"
                                                " pose=two-hand-ik_fallback\n",
                                                static_cast<unsigned long long>(
                                                    object.node.id));
                                        // Never apply the weapon-only YCD to
                                        // Abby's chest, shoulders or wrists.
                                        play.reload_composed_locals=*locomotion;
                                        play.reload_composed_keys.assign(
                                            rig.skeleton.joints.size(),0u);
                                        if(base_clip)
                                            for(auto id:base_clip->joints)
                                                play.reload_composed_keys[id]=1u;
                                        composed_reload=true;
                                    } else if(body_reload) {
                                        auto const& body_action=rig.clips.at(
                                            rig.original_pistol_reload_ref);
                                        if(!play.original_pistol_reload_pose)
                                            play.original_pistol_reload_pose=
                                                std::make_unique<SkeletonPose>(
                                                    rig.skeleton);
                                        const float weapon_duration=selected_clip->
                                            sample_rate>0.f && selected_clip->frames>1?
                                            float(selected_clip->frames-1)/
                                            selected_clip->sample_rate:0.f;
                                        const float body_duration=body_action.sample_rate>0.f &&
                                            body_action.frames>1?
                                            float(body_action.frames-1)/
                                            body_action.sample_rate:0.f;
                                        const float phase=character_reload?
                                            std::clamp(play.original_pistol_reload_seconds/
                                                std::max(.1f,grip_profile?grip_profile->reload_seconds:body_duration),
                                                0.f,1.f):
                                            weapon_duration>1.e-4f?
                                            std::clamp(play.seconds/weapon_duration,0.f,1.f):0.f;
                                        play.original_pistol_reload_pose->sample(
                                            rig.skeleton,body_action,phase*body_duration,true);
                                        if(viewport_detail::compose_upper_body_reload(
                                            rig.skeleton,*locomotion,
                                            play.original_pistol_reload_pose->local_transforms(),
                                            play.reload_composed_locals,
                                            play.reload_composed_keys,body_action,base_clip))
                                            composed_reload=true;
                                    } else if(viewport_detail::compose_upper_body_reload(
                                        rig.skeleton,*locomotion,
                                        pose.local_transforms(),
                                        play.reload_composed_locals,
                                        play.reload_composed_keys,
                                        *selected_clip,base_clip))
                                        composed_reload=true;
                                }
                                if(composed_reload) {
                                    // A complete locomotion+action pose must not
                                    // pass through preserve_unkeyed_and_blend():
                                    // that method would freeze every unkeyed leg
                                    // at the last reload frame.
                                    if(play.transition_pose.size()==
                                       play.reload_composed_locals.size()) {
                                        play.transition_seconds+=std::max(0.f,delta);
                                        auto const alpha=std::clamp(
                                            play.transition_seconds/.18f,0.f,1.f);
                                        if(alpha<1.f)
                                            for(std::size_t joint=0;
                                                joint<play.reload_composed_locals.size();
                                                ++joint) {
                                                auto& to=play.reload_composed_locals[joint];
                                                auto const& from=play.transition_pose[joint];
                                                to.position=from.position+
                                                    (to.position-from.position)*alpha;
                                                to.rotation=math::slerp(
                                                    from.rotation,to.rotation,alpha);
                                                to.scale=from.scale+
                                                    (to.scale-from.scale)*alpha;
                                            }
                                        else play.transition_pose.clear();
                                    }
                                    pose.set_local_transforms(
                                        rig.skeleton,play.reload_composed_locals,
                                        play.reload_composed_keys);
                                    if(procedural_reload)
                                        (void)viewport_detail::apply_pistol_reload_pose(
                                            rig.skeleton,pose,play.seconds,
                                            (selected_clip->frames-1)/
                                                selected_clip->sample_rate);
                                } else if(!play.base_pose.empty()) {
                                    // Ordinary clip transition: retain unkeyed
                                    // joints and crossfade without bind-pose flicker.
                                    float alpha=1.f;
                                    if(!play.transition_pose.empty()) {
                                        play.transition_seconds+=std::max(0.f,delta);
                                        alpha=std::clamp(
                                            play.transition_seconds/.22f,0.f,1.f);
                                        // Smooth both velocity endpoints of
                                        // the transition rather than blending
                                        // linearly with an abrupt acceleration.
                                        alpha=alpha*alpha*(3.f-2.f*alpha);
                                    }
                                    pose.preserve_unkeyed_and_blend(rig.skeleton,
                                        play.base_pose,play.transition_pose,alpha);
                                    if(alpha>=1.f)play.transition_pose.clear();
                                }
                                // Capture pre-IK locals to prevent accumulated grip drift.
                                play.base_pose=pose.local_transforms();
                            }
                            if(play.grounded_physics_source!=physics) {
                                // Scene restart creates a new Jolt world;
                                // never read physical body IDs from an old one.
                                play.ragdoll=endorphin::RagdollPoseBridge{};
                                play.ragdoll_recovery=endorphin::RecoveryController{};
                                play.ragdoll_skinned_frames=0;
                                play.ragdoll_muscles_on=false;
                                play.ragdoll_active_elapsed=0.f;
                                play.ragdoll_missing_getup_reported=false;
                                play.getup_reference.clear();
                                play.getup_from_pose.clear();
                                play.getup_active=false;
                                play.getup_from_aligned=false;
                                play.getup_seconds=0.f;
                                play.ragdoll_chest_valid=false;
                                play.grounded_physics_source=physics;
                                play.grounded_ignore_index=static_cast<std::size_t>(-1);
                                play.grounded.reset();
                                play.visual_root_valid=false;
                                if(physics) {
                                    auto const& bodies=physics->scene().objects;
                                    for(std::size_t i=0;i<bodies.size();++i)
                                        if(bodies[i].node.id==object.node.id) {
                                            play.grounded_ignore_index=i;
                                            break;
                                        }
                                }
                            }
                            math::float4x4 skeleton_to_mesh,rig_to_world;
                            auto const valid_basis=
                                skeleton_to_mesh.try_invert(rig.mesh_to_skeleton);
                            if(valid_basis)rig_to_world=skeleton_to_mesh*mesh_world;
                            if(play.getup_active &&valid_basis &&
                               !play.getup_from_aligned &&
                               play.getup_from_pose.size()==rig.skeleton.joints.size()) {
                                // Initial physical pose remains world-stationary
                                // when visual get-up origin shifts to Jolt floor.
                                math::float4x4 inverse;
                                auto root=static_cast<std::size_t>(play.ragdoll_profile.bodies.front().joint);
                                while(root<rig.skeleton.joints.size()&&rig.skeleton.joints[root].parent>=0)
                                    root=static_cast<std::size_t>(rig.skeleton.joints[root].parent);
                                if(root<play.getup_from_pose.size() &&
                                   inverse.try_invert(rig_to_world)) {
                                    auto const shift=math::float3{
                                        play.getup_target_feet.x-play.getup_pawn_origin.x,
                                        play.getup_target_feet.y-play.getup_pawn_origin.y,
                                        play.getup_target_feet.z-play.getup_pawn_origin.z};
                                    play.getup_from_pose[root].position=
                                        play.getup_from_pose[root].position-
                                        inverse.transform_direction(shift);
                                    play.getup_from_aligned=true;
                                }
                            }
                            // Animation -> physics transfer is atomic at
                            // the render/simulation barrier, after native YCD
                            // sampling and before any character IK or root motion.
                            // SkeletalMesh is owned by the *parent* Pawn ID.
                            const std::uint64_t ragdoll_actor=physics &&
                                (object.node.id==physics->controlled_entity() ||
                                 object.node.parent==physics->controlled_entity()) ?
                                physics->controlled_entity():0u;
                            const auto ragdoll_pawn_index=physics?
                                physics->controlled_index():std::nullopt;
                            if(ragdoll_actor && ragdoll_pawn_index)
                                play.grounded_ignore_index=*ragdoll_pawn_index;
                            bool const can_ragdoll=physics &&valid_basis &&
                                ragdoll_actor!=0 &&
                                ragdoll_pawn_index.has_value();
                            if(can_ragdoll &&physics->ragdoll_requested(ragdoll_actor)
                               &&!play.ragdoll.active()) {
                                auto profile=endorphin_load_profile(*state->project_assets,resource_path,rig.skeleton);
                                if(!profile) {
                                    northstarcpp::diagnostics::console::logf(
                                        "[WARN] [engine.endorphin] entity=%llu"
                                        " ragdoll rejected: missing or invalid Endorphin profile\n",
                                        static_cast<unsigned long long>(object.node.id));
                                    physics->clear_ragdoll_request(ragdoll_actor);
                                } else {
                                    try {
                                        std::optional<endorphin::MeshFitResult> calibrated;
                                        const auto calibration_option=std::getenv("NORTHSTARCPP_ENDORPHIN_EXPERIMENTAL_STEP");
                                        if(calibration_option&&std::strcmp(calibration_option,"1")==0&&profile->fit_geometry){
                                            calibrated=endorphin::fit_support_mesh(rig.skeleton,*profile,found->second,
                                                rig.weights,rig.mesh_to_skeleton);
                                            if(calibrated&&!profile->muscles.empty()){
                                                endorphin::calibrate_support_muscles(*profile,calibrated->segments);
                                                for(auto l:profile->support_limbs){
                                                    auto i=l.terminal;auto const& f=calibrated->segments[i];
                                                    northstarcpp::diagnostics::console::logf(
                                                        "[INFO] [engine.endorphin.calibration] limb=%u vertices=%u radius=%.3f half=%.3f torque=%.1f axis=(%.3f,%.3f,%.3f)\n",
                                                        i,calibrated->samples[i],calibrated->radii[i],f.half_length,
                                                        profile->muscles[i].torque_nm,f.axis.x,f.axis.y,f.axis.z);
                                                }
                                            }
                                        }
                                        if(play.ragdoll.start(*physics,ragdoll_actor,
                                                rig.skeleton,pose,rig_to_world,profile->bodies,profile->fit_geometry,
                                                calibrated?&*calibrated:nullptr,&*profile) &&
                                           (profile->muscles.empty()||
                                            physics->configure_ragdoll_muscles(ragdoll_actor,profile->muscles)) &&
                                           physics->suspend_ragdoll_motor(
                                                ragdoll_actor,*ragdoll_pawn_index)) {
                                            play.ragdoll_profile=*profile;
                                            play.ragdoll_active_elapsed=0.f;
                                            play.ragdoll_balance_gain=1.f;
                                            play.ragdoll_has_solver_support=false;
                                            play.ragdoll_step_candidate_reported=false;
                                            play.ragdoll_step={};
                                            play.ragdoll_fixed_started=false;
                                            play.ragdoll_muscles_on=profile->active_seconds>0.f;
                                            if(play.ragdoll_muscles_on)
                                                northstarcpp::diagnostics::console::logf(
                                                    "[INFO] [engine.endorphin] phase=active_muscles seconds=%.3f segments=%zu\n",
                                                    profile->active_seconds,profile->bodies.size());
                                            if(profile->camera!=endorphin::no_segment)
                                                (void)physics->set_ragdoll_camera_part(ragdoll_actor,profile->camera);
                                            if(profile->orientation!=endorphin::no_segment) {
                                                const auto& joint=pose.joints_world()[profile->bodies[profile->orientation].joint];
                                                auto body=joint*rig_to_world;
                                                math::float4x4 inv;
                                                if(inv.try_invert(body)) {
                                                    play.ragdoll_forward=math::normalize(inv.transform_direction(
                                                        rig_to_world.transform_direction(profile->forward)));
                                                    play.ragdoll_right=math::normalize(inv.transform_direction(
                                                        rig_to_world.transform_direction(profile->right)));
                                                }
                                            }
                                            play.ragdoll_recovery.begin_ragdoll();
                                            play.ragdoll_missing_getup_reported=false;
                                            if(play.grounded)play.grounded->reset();
                                            play.visual_root_valid=false;
                                            northstarcpp::diagnostics::console::logf(
                                                "[INFO] [engine.endorphin] entity=%llu"
                                                " phase=ragdoll bodies=%zu physics=Jolt\n",
                                                static_cast<unsigned long long>(object.node.id),
                                                profile->bodies.size());
                                        } else {
                                            if(play.ragdoll.active())
                                                play.ragdoll.stop(*physics);
                                            physics->clear_ragdoll_request(ragdoll_actor);
                                        }
                                    }catch(std::exception const& error) {
                                        if(play.ragdoll.active()) {
                                            try{play.ragdoll.stop(*physics);}catch(...){}
                                        }
                                        physics->clear_ragdoll_request(ragdoll_actor);
                                        northstarcpp::diagnostics::console::logf(
                                            "[WARN] [engine.endorphin] entity=%llu"
                                            " ragdoll start failed: %s\n",
                                            static_cast<unsigned long long>(object.node.id),
                                            error.what());
                                    }
                                }
                            }
                            const bool physical_ragdoll=can_ragdoll &&
                                play.ragdoll.active() &&
                                physics->ragdoll_motor_suspended(ragdoll_actor);
                            if(physical_ragdoll&&play.ragdoll_muscles_on&&!play.getup_active) {
                                if(!play.ragdoll_fixed_started){
                                    auto physical=physics->ragdoll_pose(ragdoll_actor,play.ragdoll.part_count());
                                    std::vector<NorthStarRagdollMotorTarget> targets;
                                    if(physical){
                                        targets.resize(physical->size());
                                        targets[0]={{0,0,0,1},0};
                                        for(std::size_t i=1;i<physical->size();++i){
                                            auto parent=play.ragdoll_profile.bodies[i].parent;
                                            auto q=endorphin::step_rot((*physical)[parent]);q.conjugate();
                                            q=(q*endorphin::step_rot((*physical)[i])).normalize();
                                            targets[i]={{q.x,q.y,q.z,q.w},1};
                                        }
                                    }
                                    auto option=std::getenv("NORTHSTARCPP_ENDORPHIN_EXPERIMENTAL_STEP");
                                    play.ragdoll_fixed_started=physics->start_ragdoll_fixed_control(
                                        ragdoll_actor,play.ragdoll_profile,targets,option&&std::strcmp(option,"1")==0);
                                    if(play.ragdoll_fixed_started)
                                        northstarcpp::diagnostics::console::logf(
                                            "[INFO] [engine.endorphin] phase=muscle_target_submitted fixed=120 segments=%zu\n",
                                            targets.size());
                                    else (void)physics->disable_ragdoll_muscles(ragdoll_actor);
                                }
                                play.ragdoll_muscles_on=play.ragdoll_fixed_started&&
                                    physics->ragdoll_fixed_control_active(ragdoll_actor);
                            }
                            #include "viewport_endorphin_lifecycle.inc"
                            // Graph + direct clip foot markers are dispatched
                            // in apply_procedural_ik, after controller creation.
                            // The physics Pawn is authoritative for world
                            // movement. Opt-in in-place sampling prevents
                            // clip root translation from double-moving the
                            // visible skeleton relative to its collision body.
                            if(!physical_ragdoll &&physics &&play.grounded_ignore_index!=
                                static_cast<std::size_t>(-1)) {
                                auto const root=skeletal_frame.root_motion_policies.find(
                                    object.node.id);
                                if(root!=skeletal_frame.root_motion_policies.end() &&
                                   root->second.rfind("capsule ",0)==0) {
                                    auto const sampled=pose.consume_visual_root_motion(
                                        rig.skeleton,root->second.substr(8));
                                    if(sampled) {
                                        if(play.visual_root_valid&&delta>0.f&&
                                           valid_basis&&physics->supports_root_motion()) {
                                            auto const local=*sampled-play.previous_visual_root;
                                            auto const world=rig_to_world.transform_direction(local);
                                            // A loop discontinuity or teleport must not
                                            // generate an enormous motor impulse.
                                            if(world.valid() &&
                                               std::hypot(world.x,world.z)<=
                                                   std::min(.20f,delta*12.f))
                                                (void)physics->enqueue_root_motion(
                                                    object.node.id,
                                                    {world.x,0.f,world.z},delta);
                                        }
                                        play.previous_visual_root=*sampled;
                                        play.visual_root_valid=true;
                                    } else play.visual_root_valid=false;
                                } else play.visual_root_valid=false;
                            } else play.visual_root_valid=false;
                            if(!physical_ragdoll) {
                            viewport_detail::apply_procedural_ik(skeletal_frame,
                                object.node.id,rig.skeleton,pose,
                                play.procedural_ik,play.procedural_ik_definitions,delta,
                                physics,valid_basis?&rig_to_world:nullptr,
                                &play.grounded,&play.grounded_foot_cache,
                                &play.grounded_body_cache,play.grounded_ignore_index,
                                graph_mode?nullptr:selected_clip,
                                play.seconds,
                                play.seconds==0.f?0.f:std::max(0.f,play.seconds-
                                    delta*(state->script_animation_overrides.count(object.node.id)?
                                        state->script_animation_overrides.at(object.node.id).playback_rate:1.f)),
                                play.seconds==0.f,
                                graph_mode?play.graph.get():nullptr);
                            if(original_pistol_stance) {
                                // Blend authentic RED4 pistol arms/fingers
                                // over the active physical locomotion pose.
                                // Preserve native bind offsets, pelvis and feet.
                                auto const& pistol=rig.clips.at(
                                    rig.original_pistol_aim_ref);
                                if(!play.original_pistol_pose)
                                    play.original_pistol_pose=
                                        std::make_unique<SkeletonPose>(rig.skeleton);
                                float const duration=pistol.sample_rate>0.f?
                                    float(pistol.frames-1)/pistol.sample_rate:0.f;
                                float const time=duration>.001f?
                                    std::fmod(std::max(0.f,play.seconds),duration):
                                    0.f;
                                play.original_pistol_pose->sample(
                                    rig.skeleton,pistol,time,true);
                                auto const* pistol_action_locals=
                                    &play.original_pistol_pose->local_transforms();
                                if(!rig.original_pistol_fingers_ref.empty()) {
                                    auto const it=rig.clips.find(
                                        rig.original_pistol_fingers_ref);
                                    if(it!=rig.clips.end()) {
                                        auto const& clip=it->second;
                                        if(!play.original_pistol_fingers_pose)
                                            play.original_pistol_fingers_pose=
                                                std::make_unique<SkeletonPose>(
                                                    rig.skeleton);
                                        // Static finger curl; preserve authored
                                        // weapon, wrist and elbow transforms.
                                        play.original_pistol_fingers_pose->sample(
                                            rig.skeleton,clip,0.f,true);
                                        play.original_pistol_fingered_locals=
                                            *pistol_action_locals;
                                        auto const& fingers=play.original_pistol_fingers_pose->
                                            local_transforms();
                                        for(auto const id:clip.joints) {
                                            if(id>=rig.skeleton.joints.size() ||
                                               id>=fingers.size())continue;
                                            auto const name=std::string_view(
                                                rig.skeleton.joints[id].name);
                                            auto const prefix=[&](std::string_view v) {
                                                return name.rfind(v,0)==0;
                                            };
                                            if((prefix("LeftHand") ||
                                                prefix("RightHand") ||
                                                prefix("LeftInHand") ||
                                                prefix("RightInHand")) &&
                                               name!="LeftHand" &&
                                               name!="RightHand")
                                                play.original_pistol_fingered_locals[id].
                                                    rotation=fingers[id].rotation;
                                        }
                                        pistol_action_locals=
                                            &play.original_pistol_fingered_locals;
                                    }
                                }
                                if(!viewport_detail::compose_upper_body_reload(
                                    rig.skeleton,pose.local_transforms(),
                                    *pistol_action_locals,
                                    play.original_pistol_locals,
                                    play.original_pistol_keyed,
                                    pistol,graph_mode?nullptr:selected_clip,1.f))
                                    throw std::runtime_error(
                                        "Original pistol YCD incompatible with rig");
                                pose.set_local_transforms(
                                    rig.skeleton,play.original_pistol_locals,
                                    play.original_pistol_keyed);
                            }
                            if(valid_basis)
                                viewport_detail::apply_distributed_lookat(
                                    skeletal_frame,object.node.id,rig.skeleton,
                                    pose,rig_to_world,delta,play.lookat,
                                    play.lookat_cache,viewport_detail::skeletal_look_forward_in_rig(
                                        rig.mesh_to_skeleton,rig.presentation_basis));
                            results=viewport_detail::evaluate_prepared_pose(input,pose);
                            } else if(play.getup_active &&
                                      play.getup_from_aligned) {
                                #include "viewport_endorphin_play_getup.inc"
                            } else {
                                // The final physical skeleton pose bypasses
                                // animator IK, ADS grip and camera look-at.
                                if(!play.ragdoll.sample(*physics,rig.skeleton,
                                        pose,rig_to_world,1.f)){
                                    auto a=play.ragdoll.pose_audit();
                                    northstarcpp::diagnostics::console::logf(
                                        "[ERROR] [engine.endorphin.pose_audit] mapped=%u position_m=%.6f angle_rad=%.6f local_m=%.6f world_m=%.6f scale=%.6f\n",
                                        a.mapped,a.position_error,a.angle_error,a.bone_length_error,a.world_length_error,a.scale_error);
                                    throw std::runtime_error("Endorphin Jolt ragdoll pose unavailable");
                                }
                                ++play.ragdoll_skinned_frames;
                                if(play.ragdoll_skinned_frames==1||play.ragdoll_skinned_frames%30==0){
                                    auto a=play.ragdoll.pose_audit();
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.endorphin.pose_audit] mapped=%u position_m=%.6f angle_rad=%.6f frame=%u bone_length_m=%.6f world_length_m=%.6f scale_error=%.6f\n",
                                        a.mapped,a.position_error,a.angle_error,play.ragdoll_skinned_frames,a.bone_length_error,a.world_length_error,a.scale_error);
                                }
                                if(play.ragdoll_skinned_frames==1)
                                    northstarcpp::diagnostics::console::logf(
                                        "[INFO] [engine.endorphin] entity=%llu"
                                        " phase=physical_skinning bones=%zu\n",
                                        static_cast<unsigned long long>(object.node.id),
                                        rig.skeleton.joints.size());
                            }
                            // Reload wrists follow their authored YCD motion.
                            // Only the local FPS complete-arm viewmodel is drawn here;
                            // the Pawn and physics transforms stay untouched.
                            // Reframing must remain active even when the weapon
                            // switches from camera_forward to an animated socket,
                            // otherwise upward camera pitch can hide it entirely.
                            publish_pose_sockets(pose,fps_arms && wants_grip);
                            for(std::size_t hand=0;hand<results.size();++hand) {
                                if(!results[hand] || !state->reported_grip_attachments.insert(
                                        object.node.id*2+hand).second)continue;
                                auto const& [target,actual,solved]=*results[hand];
                                northstarcpp::diagnostics::console::logf(
                                    "[INFO] [engine.character] %s_grip=%s"
                                    " target=(%.3f,%.3f,%.3f) wrist=(%.3f,%.3f,%.3f)"
                                    " residual=%.3f\n",
                                    fps_arms?"fps":"tps",solved?"SOLVED":"UNSOLVED",
                                    target.x,target.y,target.z,actual.x,actual.y,actual.z,
                                    (target-actual).magnitude());
                            }
                        });

                        // Native YDD mesh vertices are NOT in YMT joint space.
                        // The old Character renderer applied this basis change,
                        // but the Scene V3 CPU path skipped it. Consequently
                        // the vertices of hands rendered far from wrist sockets
                        // even when IK targets were correct.
                        auto const* final_palette=&pose.palette();
                        if(advanced_deformation && !play.ragdoll.active()) {
                            play.deformation_palette=pose.palette();
                            deformation::solve_rigid_helpers(rig.skeleton,
                                play.deformation_palette,71,true);
                            final_palette=&play.deformation_palette;
                        }
                        remap_skin_palette_to_mesh(play.mesh_space_palette,
                            *final_palette,rig.mesh_to_skeleton);
                        // GPU only for opaque materials supported by v1.
                        // The CPU path remains mandatory for custom graphs,
                        // transparent assets or external render providers.
                        // Explicit QA only: inspect the actual CPU-reference
                        // skin before any independent cloth simulation.
                        if(auto option=std::getenv("NORTHSTARCPP_QA_SKIN_STRAIN");
                           option&&option[0]=='1'&&play.ragdoll.active()&&
                           (play.getup_active||play.ragdoll_skinned_frames%15==1)){
                            auto deformed=skin_native_mesh_cpu(found->second,rig.skeleton,
                                rig.weights,play.mesh_space_palette);
                            for(auto const& section:found->second.sections){
                                if(section.first_index+section.index_count>found->second.indices.size())continue;
                                unsigned stretched=0,edges=0;float max_ratio=0,max_delta=0;
                                for(std::size_t k=section.first_index;k+2<section.first_index+section.index_count;k+=3)
                                    for(unsigned e=0;e<3;++e){
                                        auto a=found->second.indices[k+e],b=found->second.indices[k+(e+1)%3];
                                        auto const& v=found->second.vertices;
                                        auto const& w=deformed.vertices;
                                        float rest=(v[a].position-v[b].position).magnitude();
                                        float posed=(w[a].position-w[b].position).magnitude();
                                        if(rest<.005f)continue;
                                        ++edges;
                                        float ratio=posed/rest;
                                        max_ratio=std::max(max_ratio,ratio);
                                        max_delta=std::max(max_delta,posed-rest);
                                        if(ratio>2.f&&posed-rest>.01f)++stretched;
                                    }
                                northstarcpp::diagnostics::console::logf(
                                    "[QA] [engine.skin.strain] frame=%u section=%s edges=%u stretched=%u ratio=%.3f delta_m=%.6f recovery=%u seconds=%.3f\n",
                                    play.ragdoll_skinned_frames,section.name.c_str(),edges,stretched,max_ratio,max_delta,
                                    unsigned(play.getup_active),play.getup_seconds);
                            }
                        }
                        resident_skin_drawn=submit_resident();
                        bool compatible=resident_skin_drawn||gpu_skin_compatible();
                        if(resident_skin_drawn) {
                            // The provider owns indexed geometry for this entity.
                        } else if(compatible) {
                            gpu_skin_pose=&play.mesh_space_palette;
                        } else {
                            update_cpu_skin();
                        }
                        if(selected_clip && std::getenv("NORTHSTARCPP_TRACE_NPC_POSE")) {
                            static std::size_t inspected=0;
                            if((++inspected%8)==0 && inspected<240) {
                                auto ankle=rig.skeleton.joint_index("r_ankle");
                                auto const& locals=pose.local_transforms();
                                northstarcpp::diagnostics::console::logf(
                                    "[QA.NPC] entity=%llu clip=%s seconds=%.4f delta=%.4f "
                                    "ankle=(%.3f,%.3f,%.3f,%.3f) cpu=%d\n",
                                    static_cast<unsigned long long>(object.node.id),
                                    play.clip_reference.c_str(),play.seconds,delta,
                                    ankle<locals.size()?locals[ankle].rotation.x:0.f,
                                    ankle<locals.size()?locals[ankle].rotation.y:0.f,
                                    ankle<locals.size()?locals[ankle].rotation.z:0.f,
                                    ankle<locals.size()?locals[ankle].rotation.w:0.f,
                                    compatible?0:1);
                            }
                        }
                        play.pose_ready=true;
                        if(selected_clip &&
                           skeletal_frame.procedural_humanoids.count(object.node.id) &&
                           play.npc_last_native_clip!=play.clip_reference) {
                            northstarcpp::diagnostics::console::logf(
                                "[INFO] [engine.npc.animation] entity=%llu YCD=%s tracks=%zu frames=%u skin=%s\\n",
                                static_cast<unsigned long long>(object.node.id),
                                play.clip_reference.c_str(),selected_clip->joints.size(),
                                selected_clip->frames,compatible?"GPU":"CPU");
                            play.npc_last_native_clip=play.clip_reference;
                        }
                        if(procedural_npc && !play.npc_pose_reported) {
                            northstarcpp::diagnostics::console::logf(
                                "[INFO] [engine.npc.animation] entity=%llu rig_joints=%zu pose=PROCEDURAL_SKINNED\n",
                                static_cast<unsigned long long>(object.node.id),
                                rig.skeleton.joints.size());
                            play.npc_pose_reported=true;
                        }
                    }
                } catch(std::exception const& error) {
                    if(rig.invalid_clips.insert(graph_mode?std::string(graph_binding->second):play.clip_reference).second)
                        state->warn_asset(graph_mode?"Animation Graph":"YCD animation",graph_mode?std::string(graph_binding->second):play.clip_reference,error);
                }
                if(!resident_skin_drawn && !gpu_skin_pose && selected_mesh==&found->second) {
                    // A missing/broken incoming clip must NOT expose the raw
                    // bind-pose model. Hold the last known good *skin* while
                    // retaining the current entity transform and camera yaw.
                    if(!play.pose_ready ||
                       play.mesh_space_palette.size()!=rig.skeleton.joints.size())
                        continue; // Initial asset streaming: invisible, no T-pose.
                    mesh_world.identity();
                    for(unsigned row=0;row<3;++row)
                        for(unsigned col=0;col<3;++col)
                            mesh_world.elements[row][col]=
                                cube.rotation[col*3+row]*object.size;
                    mesh_world.elements[3][0]=position.x;
                    mesh_world.elements[3][1]=position.y;
                    mesh_world.elements[3][2]=position.z;
                    mesh_world=rig.presentation_basis*mesh_world;
                    viewport_detail::synchronize_skeletal_render_cube(
                        cube,mesh_world,object.size);
                    // Retaining an animated mesh without publishing its
                    // matching sockets would hide attached weapons for the
                    // entire frame during asynchronous YCD transitions.
                    if(play.pose) {
                        try {
                            publish_pose_sockets(*play.pose,true);
                        } catch(std::exception const& error) {
                            if(rig.invalid_clips.insert(resource_path+
                                    "#retained-sockets").second)
                                state->warn_asset("retained sockets",
                                    resource_path,error);
                        }
                    }
                    resident_skin_drawn=submit_resident();
                    if(resident_skin_drawn) {
                        // Retained pose is also consumed by the provider.
                    } else if(gpu_skin_compatible())
                        gpu_skin_pose=&play.mesh_space_palette;
                    else {
                        try {
                            update_cpu_skin();
                        } catch(std::exception const& error) {
                            if(rig.invalid_clips.insert(resource_path+"#skin-fallback").second)
                                state->warn_asset("retained skin",resource_path,error);
                            continue; // Never draw original, unskinned YDD.
                        }
                    }
                }
                if(qa_skin_trace_this_frame) {
                    const char* path=resident_skin_drawn?"GPU_RESIDENT":gpu_skin_pose?"GPU_SKIN":
                        selected_mesh==&play.cpu_mesh?"CPU_SKIN":"UNRESOLVED";
                    std::fprintf(stderr,
                        "[QA] [render.skin_selected] entity=%llu path=%s cpu_vertices=%zu cpu_indices=%zu"
                        " palette=%zu compact_attempted=%u compact_ready=%u\n",
                        static_cast<unsigned long long>(object.node.id),path,play.cpu_mesh.vertices.size(),
                        play.cpu_mesh.indices.size(),play.mesh_space_palette.size(),
                        unsigned(rig.compact_skin_attempted),unsigned(bool(rig.compact_skin_sections)));
                }
            }
            // An animated native model must NEVER be drawn in its raw
            // YMT bind pose, even when the animation component temporarily
            // disappears while switching clips or camera modes.
            if((animation!=animation_bindings.end() ||graph_mode ||
                has_retained_pose) &&
               rig_it==state->cached_native_skins.end())
                continue;
            if(resident_skin_drawn){
                if(static_cast<int>(i)==selected || (selected==-2 && localPawn(object)))focus=position;
                continue;
            }
            auto const& mesh=*selected_mesh;
            // Native static YDR/YDD: reject only if the COMPLETE transformed
            // local AABB sphere lies outside the conservative view. Hardware
            // clipping still handles all near-plane intersections.
            static const bool disable_native_frustum=[] {
                auto const* flag=std::getenv(
                    "NORTHSTARCPP_DISABLE_NATIVE_FRUSTUM_CULL");
                return flag && flag[0]=='1';
            }();
            if(!disable_native_frustum && visibility_pass &&
               (!gizmo || editorCulling) &&
               (selected<0 || i!=static_cast<std::size_t>(selected)) &&
               object.mass==0.f && !bone_attached && !view &&
               !gpu_skin_pose && selected_mesh==&found->second &&
               !state->cached_native_skins.count(resource_path)) {
                auto sphere=viewport_detail::native_visibility_sphere(
                    mesh,cube,position,object.size);
                sphere.radius+=foliage_bend_margin;
                if(!visibility_pass->visible(sphere))continue;
            }
            // Preserve each native MeshPart's YMAT slot and UV topology.
            // The explicit scene material (if any) overrides every part.
            auto arm_triangle=[&](std::size_t k) -> bool {
                if(!fps_skin_mask)return true;
                auto const& mask=*fps_skin_mask;
                if(k+2>=mesh.indices.size())return false;
                for(unsigned v=0;v<3;++v) {
                    auto const index=mesh.indices[k+v];
                    if(index>=mask.size() || !mask[index])return false;
                }
                return true;
            };
            std::optional<SkyWindSample> foliage_wind;
            auto submit_range=[&](std::size_t begin,std::size_t count,
                                  std::string const& material,std::size_t section_index) {
                if(begin>mesh.indices.size() || count>mesh.indices.size()-begin ||
                   count%3!=0)
                    throw std::invalid_argument("Invalid scene mesh section range");
                if(gpu_skin_pose) {
                    auto& rig=rig_it->second;
                    auto& cached=first_person_arm_mesh?
                        rig.gpu_arm_sections:
                        rig.gpu_sections;
                    const bool compact=gpu_skin_pose->size()>NORTHSTARCPP_SKIN_MAX_JOINTS;
                    if(!compact && !cached) {
                        const auto provider=state->module->provider();
                        const auto version=state->module->version();
                        diagnostics::FrameProfileScope::measure_current(
                            diagnostics::FrameStage::asset_streaming,[&] {
                                auto prepared=viewport_detail::prepare_skin_sections(
                                    {mesh,rig.weights,fps_skin_mask,provider,version},
                                    state->skin_cache_dir);
                                if(!state->skin_cache_dir.empty())
                                    northstarcpp::diagnostics::console::logf("[INFO] [engine.assets] ydd_gpu_ddc=%s variant=%s %s\n",
                                        prepared.cache_hit?"hit":"miss",
                                        first_person_arm_mesh?"arms":"full",resource_path.c_str());
                                cached=std::move(prepared.sections);
                            });
                    }
                    auto const& vertices=compact?
                        rig.compact_skin_sections->at(section_index).vertices:
                        cached->at(section_index);
                    if(vertices.empty())return;
                    std::optional<viewport_detail::SkinFrameBatches::Palette> section_palette;
                    if(compact) {
                        std::vector<math::float4x4> local;
                        deformation::gather_section_palette(local,*gpu_skin_pose,
                            rig.compact_skin_sections->at(section_index));
                        section_palette=skin_batches.append_palette(local,mesh_world);
                    } else {
                        if(!gpu_skin_palette)
                            gpu_skin_palette=skin_batches.append_palette(*gpu_skin_pose,mesh_world);
                        section_palette=gpu_skin_palette;
                    }
                    // GPU picking has a hard budget. Never do the expensive
                    // eight-weight CPU skin projection once that budget is
                    // exceeded; preserve visible GPU geometry in full.
                    if(collect_pick && pick_complete) {
                        auto const* palette=skin_batches.palette_data(*section_palette);
                        for(auto const& point:vertices) {
                            if(pick_triangles.size()>=180000u) {
                                pick_complete=false;
                                break;
                            }
                            // The visible skin shader uses world-space palette
                            // matrices. Mirror only the position transform for
                            // depth-correct selection; materials still use GPU skin.
                            Vector3 weighted{};
                            float total=0.f;
                            for(unsigned joint=0;joint<8;++joint) {
                                float const w=point.weights[joint];
                                if(w<=0.f)continue;
                                auto const index=point.joints[joint];
                                if(index>=section_palette->joint_count) {
                                    pick_complete=false;break;
                                }
                                auto const* m=palette+std::size_t(index)*16;
                                weighted.x+=w*(point.x*m[0]+point.y*m[4]+point.z*m[8]+m[12]);
                                weighted.y+=w*(point.x*m[1]+point.y*m[5]+point.z*m[9]+m[13]);
                                weighted.z+=w*(point.x*m[2]+point.y*m[6]+point.z*m[10]+m[14]);
                                total+=w;
                            }
                            if(total<=1.e-5f)pick_complete=false;
                            else add_pick(weighted);
                        }
                    }
                    skin_batches.add_draw(state->cached_materials.at(material),
                                          vertices,*section_palette);
                    return;
                }
                // Only original opaque static mesh sections can use the
                // immutable indexed GPU path. Transparencies, custom graph,
                // skinned, editor-picking and external providers use the
                // original full-resolution triangle stream unchanged.
                // CPU skinning updates the transient vertex positions on EVERY
                // frame. Never register that scratch mesh as immutable GPU
                // geometry: doing so freezes the first sampled pose, making
                // locomoting NPCs slide even though YCD advances correctly.
                render::weather::FoliageWindDeformer foliage;
                if(!bone_attached && rig_it==state->cached_native_skins.end()) {
                    if(auto const* response=foliage_profile_for(material)) {
                        if(!foliage_wind)foliage_wind=state->world_wind.at(position.x,position.y,position.z);
                        foliage=render::weather::make_foliage_wind_deformer(
                            *response,*foliage_wind,state->world_wind.seconds,mesh,cube,position);
                    }
                }
                const bool moving_foliage=foliage.inverse_height>0.f &&
                    std::hypot(foliage.bend.x,foliage.bend.y,foliage.bend.z)>.00001f;
                if(selected_mesh==&found->second &&
                   !gpu_skin_pose && !fps_skin_mask && !collect_pick && !gizmo &&
                   state->try_stage_rigid_section(resource_path,mesh,material,begin,count,
                       object.node.id,cube,position,object.size,foliage))
                    return;
                if(!material.empty()) {
                    if(!state->material_api && !state->material_api_v2)
                        throw std::runtime_error(
                            "Native YDD/YDR requires render Materials ABI v1 or v2");
                    auto& batch=material_vertices(material);
                    // Only an immutable, non-skinned static preview object
                    // may reuse transformed CPU stream vertices between
                    // camera-only frames. The original indexed geometry is
                    // never decimated or altered.
                    // Runtime Player should reuse unchanged static transformed vertices
                    // just like Qt Editor. Explicit QA opt-out supports A/B.
                    static const bool disable_runtime_static_cache=[] {
                        auto const* value=std::getenv(
                            "NORTHSTARCPP_DISABLE_STATIC_MESH_CPU_CACHE");
                        return value && value[0]=='1';
                    }();
                    bool const can_cache=(state->preview_static_cache_enabled ||
                        (!gizmo && !disable_runtime_static_cache)) &&
                        !moving_foliage && !gpu_skin_pose && !fps_skin_mask &&
                        !state->cached_native_skins.count(resource_path) &&
                        !skeletal_frame.attachments.count(object.node.id);
                    if(can_cache && count &&
                       count<=NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES) {
                        std::array<float,13> world{};
                        for(unsigned axis=0;axis<9;++axis)
                            world[axis]=cube.rotation[axis];
                        world[9]=position.x;world[10]=position.y;
                        world[11]=position.z;world[12]=object.size;
                        // Unique scene-index/section-offset pair: no per-frame
                        // heap allocation for path and material names.
                        const std::uint64_t cache_key=
                            (std::uint64_t(i)<<32)|std::uint64_t(begin);
                        auto& cache=state->preview_material_cache;
                        auto found=cache.find(cache_key);
                        if(found!=cache.end() &&
                           found->second.transform==world &&
                           found->second.source==&mesh &&
                           found->second.index_count==count) {
                            auto const& vertices=found->second.vertices;
                            if(batch.size()>NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES-
                                vertices.size())
                                throw std::runtime_error("Material mesh vertex limit exceeded");
                            batch.insert(batch.end(),vertices.begin(),vertices.end());
                            // Keep exact GPU actor picking: cached mesh
                            // positions still contribute to per-frame ID
                            // triangles even when transforms are reused.
                            if(collect_pick)
                                for(auto const& v:vertices)
                                    add_pick({v.x,v.y,v.z});
                            ++state->preview_frame_hits;
                            state->preview_frame_vertices+=vertices.size();
                            return;
                        }
                        if(found!=cache.end()) {
                            state->preview_cache_vertices-=found->second.vertices.size();
                            cache.erase(found);
                        }
                        // CPU-only cache remains strictly bounded; 256 MiB showed no
                        // stable benefit in the real Cyberpunk A/B profile.
                        constexpr std::size_t limit=2500000u; // <=80 MiB
                        if(count<=limit-state->preview_cache_vertices) {
                            State::PreviewMaterialCacheEntry entry;
                            entry.transform=world;
                            entry.source=&mesh;
                            entry.first_index=begin;
                            entry.index_count=count;
                            entry.vertices.reserve(count);
                            for(std::size_t k=begin;k<begin+count;++k) {
                                auto const& v=mesh.vertices.at(mesh.indices[k]);
                                auto const point=transformed({
                                    v.position.x*object.size,v.position.y*object.size,
                                    v.position.z*object.size},cube,position);
                                auto const normal=normal_direction(v.normal,cube);
                                entry.vertices.push_back({point.x,point.y,point.z,
                                    normal.x,normal.y,normal.z,v.u,v.v});
                            }
                            if(batch.size()>NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES-
                                entry.vertices.size())
                                throw std::runtime_error("Material mesh vertex limit exceeded");
                            batch.insert(batch.end(),
                                entry.vertices.begin(),entry.vertices.end());
                            if(collect_pick)
                                for(auto const& v:entry.vertices)
                                    add_pick({v.x,v.y,v.z});
                            state->preview_cache_vertices+=entry.vertices.size();
                            cache.emplace(cache_key,std::move(entry));
                            return;
                        }
                    }
                    for(std::size_t k=begin;k<begin+count;++k) {
                        if(!arm_triangle(begin+((k-begin)/3)*3))continue;
                        auto const& v=mesh.vertices.at(mesh.indices[k]);
                        auto point=transformed({
                            v.position.x*object.size,v.position.y*object.size,
                            v.position.z*object.size},cube,position);
                        auto normal=normal_direction(v.normal,cube);
                        if(moving_foliage)foliage.apply(v.position.y,point,normal);
                        push_material(batch,point,normal,v.u,v.v);
                    }
                } else {
                    if(mesh_vertices.size()+count>300000)
                        throw std::runtime_error("Scene triangle budget exceeded");
                    auto const color=static_cast<int>(i)==selected ?
                        0xffd474u : object.color;
                    for(std::size_t k=begin;k<begin+count;++k) {
                        if(!arm_triangle(begin+((k-begin)/3)*3))continue;
                        auto const& v=mesh.vertices.at(mesh.indices[k]);
                        auto const world=transformed({
                            v.position.x*object.size,v.position.y*object.size,
                            v.position.z*object.size},cube,position);
                        mesh_vertices.push_back({world.x,world.y,world.z,color});
                        add_pick(world);
                    }
                }
            };
            if(!mesh.sections.empty()) {
                for(std::size_t index=0;index<mesh.sections.size();++index) {
                    auto const& section=mesh.sections[index];
                    submit_range(section.first_index,section.index_count,
                        has_material ? *material_ref : section.material_reference,index);
                }
            } else {
                submit_range(0,mesh.indices.size(),
                    has_material ? *material_ref : std::string{},0);
            }
            if (static_cast<int>(i)==selected || (selected==-2 && localPawn(object)))
                focus=position;
            continue;
        }
        if(has_material) {
            // The default scene cube also participates in the exact same
            // material pipeline. Its six faces have independent 0..1 UVs.
            // This is a real GPU material draw, not an assigned image on
            // the old color-only cube proxy.
            static constexpr float faces[6][4][3]{
                {{-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1},{-1, 1, 1}},
                {{ 1,-1,-1},{-1,-1,-1},{-1, 1,-1},{ 1, 1,-1}},
                {{-1, 1, 1},{ 1, 1, 1},{ 1, 1,-1},{-1, 1,-1}},
                {{-1,-1,-1},{ 1,-1,-1},{ 1,-1, 1},{-1,-1, 1}},
                {{ 1,-1, 1},{ 1,-1,-1},{ 1, 1,-1},{ 1, 1, 1}},
                {{-1,-1,-1},{-1,-1, 1},{-1, 1, 1},{-1, 1,-1}}
            };
            static const Vector3 normals[6]{{0,0,1},{0,0,-1},
                {0,1,0},{0,-1,0},{1,0,0},{-1,0,0}};
            static constexpr unsigned triangles[6]{0,1,2,0,2,3};
            static constexpr float uvs[4][2]{{0,1},{1,1},{1,0},{0,0}};
            auto& batch=material_vertices(*material_ref);
            auto const middle=Vector3{
                object.position.x,object.position.y+object.size*.5f,
                object.position.z};
            for(unsigned face=0;face<6;++face) {
                auto const normal=normal_direction(normals[face],cube);
                for(auto const index:triangles) {
                    auto const& v=faces[face][index];
                    auto const point=transformed({
                        v[0]*object.size*.5f,v[1]*object.size*.5f,
                        v[2]*object.size*.5f},cube,middle);
                    push_material(batch,point,normal,uvs[index][0],uvs[index][1]);
                }
            }
            if(static_cast<int>(i)==selected ||
               (selected==-2 && localPawn(object)))focus=position;
            continue;
        }
        if (static_cast<int>(i) == selected) {
            selected_render_index = static_cast<int>(cubes.size());
            focus = position;
        } else if (selected == -2 && localPawn(object)) {
            focus = position;
        }
        if(state->world_surfaces_ready) {
            auto const* over=frame_index.surface(object.node.id);
            auto const id=over?*over:
                world_surface_category(object.node.layer.empty()?object.name:
                    object.node.layer+" "+object.name);
            surface_ids.push_back(id);
            if(id)cube.rgb=0xffffffu; // preserve source surface albedo
        }
        state->cube_actor_map.resize(cubes.size()+1,-1);
        state->cube_actor_map.back()=static_cast<int>(i);
        cubes.push_back(cube);
        if(collect_pick)pick_cube_entities.push_back(current_pick_entity);
        ++state->asset_stats.cube_proxies;
    }
    };
    draw_actors(false);

    const auto qa_r2=qa_render_breakdown?RenderClock::now():qa_r1;
    if (fps) focus = fps->eye(scene);
    if (camera_pose) focus = camera_pose->position;

    auto const hlod_preload=preload_hlod_sources(scene,scene_world,streaming);
    const auto qa_hlod_preload_done=qa_render_breakdown?
        RenderClock::now():qa_r2;
    diagnostics::FrameProfileScope::record_hlod_current(
        hlod_preload.started,hlod_preload.deferred);
    // HLOD substitutes geometry only when a complete supported mesh fits the
    // current frame. Failed proxies restore their original actors below;
    // their aggregate bounds must never become opaque world geometry.
    std::size_t hlod_fallback_clusters=0,hlod_shading_fallbacks=0;
    std::size_t hlod_unbakeable_fallbacks=0,hlod_budget_fallbacks=0;
    if (streaming) {
        for (auto const& proxy:scene_world->hlod_proxies()) {
            bool original_shading=false;
            auto needs_original_material=[&](std::string const& material) {
                if(material.empty())return false;
                auto const found=state->cached_materials.find(material);
                // A cold material must first resolve through the original
                // actor path; guessing opaque would bypass alpha/wind rules.
                if(found==state->cached_materials.end())return true;
                bool const preserve=viewport_detail::hlod_needs_original_shading(
                    found->second.blend_mode,found->second.foliage_wind.active());
                original_shading|=preserve;
                return preserve;
            };
            auto const* baked=viewport_detail::resolve_hlod_mesh(
                scene,proxy,state->cached_meshes,state->cached_hlod_meshes,
                [&](std::uint64_t id) -> std::string {
                    auto const* value=frame_index.material(id);
                    return value?*value:std::string{};
                },
                [&](std::string const& ref,std::uint64_t id) {
                    if(state->cached_native_skins.count(ref)>0 ||
                       state->hlod_unbakeable_assets.count(ref)>0 ||
                       skeletal_frame.attachments.count(id)>0)return true;
                    if(auto const* material=frame_index.material(id))
                        return needs_original_material(*material);
                    auto const source=state->cached_meshes.find(ref);
                    if(source==state->cached_meshes.end())return true;
                    for(auto const& section:source->second.sections)
                        if(needs_original_material(section.material_reference))return true;
                    return false;
                },reinterpret_cast<std::uintptr_t>(scene_world));
            if(baked && (state->triangle_api || state->material_api ||
                         state->material_api_v2)) {
                std::unordered_map<std::string,std::size_t> needed;
                std::size_t untextured=0;
                for(auto const& section:baked->sections) {
                    if(section.material_reference.empty())
                        untextured+=section.index_count;
                    else needed[section.material_reference]+=section.index_count;
                }
                bool enough=mesh_vertices.size()<=300000u &&
                    untextured<=300000u-mesh_vertices.size() &&
                    (untextured==0 || state->triangle_api);
                if(!needed.empty() && !state->material_api &&
                   !state->material_api_v2)enough=false;
                if(enough)for(auto const& [material,count]:needed) {
                    auto& batch=material_vertices(material);
                    if(count>NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES-
                             batch.size()) {enough=false;break;}
                }
                if(enough) {
                    for(auto const& section:baked->sections) {
                        bool const textured=!section.material_reference.empty();
                        auto* batch=textured?&material_vertices(
                            section.material_reference):nullptr;
                        auto const end=section.first_index+section.index_count;
                        for(auto k=section.first_index;k<end;++k) {
                            auto const& v=baked->vertices[baked->indices[k]];
                            if(batch)batch->push_back({v.position.x,v.position.y,
                                v.position.z,v.normal.x,v.normal.y,v.normal.z,
                                v.u,v.v});
                            else mesh_vertices.push_back({v.position.x,v.position.y,
                                v.position.z,proxy.color});
                        }
                    }
                    ++state->asset_stats.baked_hlod_clusters;
                    if(collect_pick)pick_complete=false; // not actor geometry
                    continue;
                }
            }
            hlod_originals.restore(proxy.members);
            ++hlod_fallback_clusters;
            if(original_shading)++hlod_shading_fallbacks;
            else if(!baked)++hlod_unbakeable_fallbacks;
            else ++hlod_budget_fallbacks;
        }
    }
    if(hlod_originals.size())draw_actors(true);
    if(hlod_fallback_clusters) {
        static unsigned fallback_reports=0;
        if(fallback_reports++<3u || fallback_reports%120u==0u)
            northstarcpp::diagnostics::console::logf(
                "[INFO] [engine.hlod] original_fallback clusters=%zu members=%zu"
                " shading=%zu unbakeable=%zu frame_budget=%zu opaque_aabb=0\n",
                hlod_fallback_clusters,hlod_originals.size(),hlod_shading_fallbacks,
                hlod_unbakeable_fallbacks,hlod_budget_fallbacks);
    }
    const auto qa_hlod_complete=qa_render_breakdown?RenderClock::now():qa_r2;
    // In-editor streaming visualization. Render 3D cell AABB edges through
    // the same GPU provider, without exposing debug-specific ABI pointers.
    // Limit work and draw distances to protect the frame budget.
    if (streaming && show_streaming_debug && !fps) {
        constexpr std::size_t max_cells=256;
        std::size_t emitted=0;
        auto edge=[&](Vector3 a,Vector3 b,std::uint32_t color) {
            if (cubes.size()>=max_scene_objects) return;
            NorthStarRenderCube line{};
            line.x=(a.x+b.x)*0.5f;
            line.y=(a.y+b.y)*0.5f-0.5f;
            line.z=(a.z+b.z)*0.5f;
            line.size=1.f;
            line.rgb=color;
            line.rotation[0]=std::max(0.09f,std::abs(b.x-a.x));
            line.rotation[4]=std::max(0.09f,std::abs(b.y-a.y));
            line.rotation[8]=std::max(0.09f,std::abs(b.z-a.z));
            cubes.push_back(line);
        };
        for (auto const& cell:scene_world->source().cells) {
            if (emitted>=max_cells || cubes.size()+12>=max_scene_objects) break;
            auto const cx=(cell.minimum.x+cell.maximum.x)*0.5f;
            auto const cz=(cell.minimum.z+cell.maximum.z)*0.5f;
            auto const dx=cx-focus.x;
            auto const dz=cz-focus.z;
            if (dx*dx+dz*dz>600.f*600.f) continue;
            ++emitted;
            std::uint32_t color=cell.always_loaded ? 0x729bdfu :
                scene_world->cell_loaded(cell.name) ? 0x51c68fu : 0xb66d75u;
            auto const x0=cell.minimum.x,x1=cell.maximum.x;
            auto const y0=cell.minimum.y,y1=cell.maximum.y;
            auto const z0=cell.minimum.z,z1=cell.maximum.z;
            edge({x0,y0,z0},{x1,y0,z0},color);
            edge({x0,y0,z1},{x1,y0,z1},color);
            edge({x0,y1,z0},{x1,y1,z0},color);
            edge({x0,y1,z1},{x1,y1,z1},color);
            edge({x0,y0,z0},{x0,y1,z0},color);
            edge({x0,y0,z1},{x0,y1,z1},color);
            edge({x1,y0,z0},{x1,y1,z0},color);
            edge({x1,y0,z1},{x1,y1,z1},color);
            edge({x0,y0,z0},{x0,y0,z1},color);
            edge({x1,y0,z0},{x1,y0,z1},color);
            edge({x0,y1,z0},{x0,y1,z1},color);
            edge({x1,y1,z0},{x1,y1,z1},color);
        }
    }

    // D3D11/D3D12 retain the analytic GPU grid; Vulkan's temporary
    // geometric fallback must never extend its strips to the horizon.
    if(gizmo && gizmo->show_grid && camera_pose && !fps &&
       !state->editor_grid_api) {
        auto const layout=editor_grid::build(
            *camera_pose,gizmo->grid_width,gizmo->grid_height);
        auto const minor=std::clamp(layout.minor_step*.022f,.009f,20.f);
        const bool vk=state->module->provider()=="vulkan";
        const float radius=std::clamp(camera_pose->far_plane*.24f,30.f,190.f);
        for(auto const& line:layout.lines) {
            if(cubes.size()>=max_scene_objects)break;
            if(vk) {
                const bool x_axis=std::abs(line.to.x-line.from.x)>.01f;
                const float fixed=x_axis?line.from.z:line.from.x;
                const float camera_fixed=x_axis?
                    camera_pose->position.z:camera_pose->position.x;
                const float perp=fixed-camera_fixed;
                if(std::abs(perp)>=radius)continue;
                const float half=std::sqrt(radius*radius-perp*perp);
                const float center=x_axis?
                    camera_pose->position.x:camera_pose->position.z;
                const float a=x_axis?line.from.x:line.from.z;
                const float b=x_axis?line.to.x:line.to.z;
                const float lo=std::max(std::min(a,b),center-half);
                const float hi=std::min(std::max(a,b),center+half);
                if(hi-lo<.01f)continue;
                const int segments=std::clamp(
                    int(std::ceil((hi-lo)/24.f)),1,16);
                const float thickness=line.origin?minor*2.f:
                    line.major?minor*1.35f:minor;
                for(int i=0;i<segments &&
                    cubes.size()<max_scene_objects;++i) {
                    const float a0=lo+(hi-lo)*float(i)/segments;
                    const float a1=lo+(hi-lo)*float(i+1)/segments;
                    const float mid=(a0+a1)*.5f;
                    const float dist=std::hypot(perp,mid-center);
                    const float fade=std::clamp(
                        (radius-dist)/(radius*.35f),0.f,1.f);
                    if(fade<.07f)continue;
                    auto color=[&](int shift) {
                        const float value=float((line.color>>shift)&255u);
                        const float bg=float((0x18283bu>>shift)&255u);
                        return std::uint32_t(std::clamp(
                            bg+(value-bg)*fade,0.f,255.f));
                    };
                    NorthStarRenderCube strip{};
                    strip.size=1.f;
                    strip.rgb=(color(16)<<16)|(color(8)<<8)|color(0);
                    strip.x=x_axis?mid:fixed;
                    strip.z=x_axis?fixed:mid;
                    strip.y=.018f-.5f;
                    strip.rotation[0]=x_axis?a1-a0:thickness;
                    strip.rotation[4]=std::max(.008f,minor*.25f);
                    strip.rotation[8]=x_axis?thickness:a1-a0;
                    cubes.push_back(strip);
                }
                continue;
            }
            // Legacy external providers without analytic grid ABI.
            NorthStarRenderCube strip{};
            strip.size=1.f;
            strip.rgb=line.color;
            strip.x=(line.from.x+line.to.x)*.5f;
            strip.y=.012f-.5f;
            strip.z=(line.from.z+line.to.z)*.5f;
            strip.rotation[0]=std::max(minor*.75f,
                std::abs(line.to.x-line.from.x));
            strip.rotation[4]=std::max(.008f,minor*.25f);
            strip.rotation[8]=std::max(minor*.75f,
                std::abs(line.to.z-line.from.z));
            auto const thickness=line.origin?minor*2.f:
                line.major?minor*1.35f:minor;
            if(std::abs(line.to.x-line.from.x)>.01f)
                strip.rotation[8]=thickness;
            else strip.rotation[0]=thickness;
            cubes.push_back(strip);
        }
    }

    if(gizmo && gizmo->show_collisions && !fps)
        viewport_debug::append_colliders(cubes,scene,selected);

    // Editor transform overlay: colored axis handles and rotation rings. These
    // are transient GPU draw commands, not scene/ECS objects or physics bodies.
    if (gizmo && selected >= 0 &&
        static_cast<std::size_t>(selected) < scene.objects.size() && !fps) {
        auto const center=scene.objects[static_cast<std::size_t>(selected)].position;
        auto const add=[](Vector3 a, Vector3 b)->Vector3 {
            return {a.x+b.x,a.y+b.y,a.z+b.z};
        };
        auto const mul=[](Vector3 a,float t)->Vector3 {
            return {a.x*t,a.y*t,a.z*t};
        };
        auto const cross=[](Vector3 a,Vector3 b)->Vector3 {
            return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
        };
        auto const normalize=[](Vector3 v)->Vector3 {
            float const length=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
            if (length<1e-5f) return {1.f,0.f,0.f};
            return {v.x/length,v.y/length,v.z/length};
        };
        auto segment=[&](Vector3 a,Vector3 b,std::uint32_t rgb,float thickness) {
            if (cubes.size()>=max_scene_objects) return;
            auto const tangent=normalize({b.x-a.x,b.y-a.y,b.z-a.z});
            auto const side=normalize(cross(tangent,std::abs(tangent.y)>.9f
                ? Vector3{0.f,0.f,1.f} : Vector3{0.f,1.f,0.f}));
            auto const up=cross(tangent,side);
            float const length=std::sqrt((b.x-a.x)*(b.x-a.x)+
                (b.y-a.y)*(b.y-a.y)+(b.z-a.z)*(b.z-a.z));
            NorthStarRenderCube line{};
            line.x=(a.x+b.x)*.5f;
            line.y=(a.y+b.y)*.5f-.5f;
            line.z=(a.z+b.z)*.5f;
            line.size=1.f;
            line.rgb=rgb;
            line.rotation[0]=tangent.x*length; line.rotation[3]=tangent.y*length; line.rotation[6]=tangent.z*length;
            line.rotation[1]=side.x*thickness; line.rotation[4]=side.y*thickness; line.rotation[7]=side.z*thickness;
            line.rotation[2]=up.x*thickness; line.rotation[5]=up.y*thickness; line.rotation[8]=up.z*thickness;
            cubes.push_back(line);
        };
        std::uint32_t const colors[3]{0xf46b73u,0x5ce4a1u,0x64a8ffu};
        for (unsigned axis=0;axis<3;++axis) {
            auto const direction=gizmo->axes[axis];
            auto const color=gizmo->active_axis==static_cast<int>(axis) ?
                0xffd66bu : colors[axis];
            if (gizmo->mode==1) {
                auto const u=normalize(cross(direction,
                    std::abs(direction.y)>.9f ? Vector3{0.f,0.f,1.f} : Vector3{0.f,1.f,0.f}));
                auto const v=cross(direction,u);
                constexpr float tau=6.283185307179586f;
                constexpr int segments=56;
                for (int i=0;i<segments && cubes.size()<max_scene_objects;++i) {
                    float const t0=tau*float(i)/float(segments);
                    float const t1=tau*float(i+1)/float(segments);
                    auto point=[&](float angle) {
                        return add(center,add(mul(u,gizmo->length*.8333333f*std::cos(angle)),
                            mul(v,gizmo->length*.8333333f*std::sin(angle))));
                    };
                    segment(point(t0),point(t1),color,
                            std::max(.018f,gizmo->length*.028f));
                }
            } else {
                auto const tip=add(center,mul(direction,gizmo->length));
                segment(center,tip,color,
                    std::max(.018f,gizmo->length*.025f));
                if(gizmo->mode==0) {
                    // Four short rods form a true spatial arrowhead, rather
                    // than the old indistinguishable lines with no handles.
                    auto const seed=std::abs(direction.y)>.9f?
                        Vector3{0.f,0.f,1.f}:Vector3{0.f,1.f,0.f};
                    auto const u=normalize(cross(direction,seed));
                    auto const v=normalize(cross(direction,u));
                    auto const base=add(tip,mul(direction,-gizmo->length*.19f));
                    float const wing=gizmo->length*.095f;
                    float const thickness=std::max(.018f,gizmo->length*.025f);
                    for(auto const side:{u,mul(u,-1.f),v,mul(v,-1.f)})
                        segment(add(base,mul(side,wing)),tip,color,thickness);
                }else if (gizmo->mode==2 && cubes.size()<max_scene_objects) {
                    // Scale is a solid square cube at the end of each axis,
                    // consistently anchored along Y regardless of zoom.
                    NorthStarRenderCube handle{};
                    handle.size=std::max(.08f,gizmo->length*.19f);
                    handle.x=tip.x;
                    handle.y=tip.y-handle.size*.5f;
                    handle.z=tip.z;
                    handle.rgb=color;
                    handle.rotation[0]=handle.rotation[4]=handle.rotation[8]=1.f;
                    cubes.push_back(handle);
                }
            }
        }
    }

    const auto qa_pre_terrain=qa_render_breakdown?RenderClock::now():qa_hlod_complete;
    #include "viewport_procedural_terrain_batches.inc"
    const auto qa_post_terrain=qa_render_breakdown?RenderClock::now():qa_pre_terrain;
    auto const scene_materials = state->prepare_scene_materials(pick_complete);
    auto material_vertex_total = scene_materials.vertex_count;
    bool needs_material_v2 = scene_materials.requires_v2;
    auto& gpu_materials=state->frame_scratch.gpu_materials;
    auto& gpu_materials_v2=state->frame_scratch.gpu_materials_v2;
    auto& material_keys=state->frame_scratch.material_keys;
    const auto qa_post_materials=qa_render_breakdown?RenderClock::now():qa_post_terrain;
    #include "viewport_world_ui_batches.inc"
    auto const& gpu_skinned_batches=skin_batches.build();
    // Short-lived shot visuals never enter the physics scene or allocate a
    // rigid body. All GPU providers receive the same bounded proxy geometry.
    // Scripted non-FPS scenes have no explicit CameraPose override, but
    // still need real alpha weather sprites, not opaque debug cubes.
    CameraPose weather_camera{};
    if(!camera_pose) {
        auto const observer=state->sky_environment.observer();
        weather_camera.position={float(observer.x),float(observer.y),float(observer.z)};
        weather_camera.yaw=fps?fps->yaw():0.f;
        weather_camera.pitch=fps?fps->pitch():0.f;
    }
    if(weapon_fx && state->material_api_v2) {
        // Project impacts onto real world/material triangles when present.
        // The bounded projector uses the same provider-neutral blended
        // materials as weapon sprites; unsupported geometry retains its
        // existing transient contact-mark fallback.
        if(viewport_detail::append_sand_footprints(*weapon_fx,
            camera_pose?*camera_pose:weather_camera,terrain_chunks,
            state->frame_scratch,gpu_materials,gpu_materials_v2,material_keys)>0)
            needs_material_v2=true;
        if(viewport_detail::append_projected_impact_decals(
            *weapon_fx,state->frame_scratch,gpu_materials,
            gpu_materials_v2,material_keys)>0)
            needs_material_v2=true;
        // Smooth, alpha-textured VFX using the same D3D12/D3D11 Materials V2
        // path as world materials. No per-effect opaque debug cubes.
        if(viewport_detail::append_weapon_sprites(
            *weapon_fx,camera_pose?*camera_pose:weather_camera,
            state->frame_scratch,gpu_materials,gpu_materials_v2,material_keys,
            state->project_assets?&*state->project_assets:nullptr)>0)
            needs_material_v2=true;
    } else if(weapon_fx) {
        // Legacy external providers lacking blended material ABI only.
        for(auto const& effect:weapon_fx->visuals()) {
            if(cubes.size()>=max_scene_objects)break;
            NorthStarRenderCube cube{};
            cube.x=effect.position.x;
            cube.y=effect.position.y-.5f*effect.scale.y; // center correctly at muzzle
            cube.z=effect.position.z;
            cube.size=1.f;
            cube.rgb=effect.rgb;
            cube.rotation[0]=effect.scale.x;
            cube.rotation[4]=effect.scale.y;
            cube.rotation[8]=effect.scale.z;
            cubes.push_back(cube);
        }
    }
    #include "viewport_weapon_axis_debug.inc"
    state->cube_actor_map.resize(cubes.size(),-1);
    NorthStarRenderFrame const frame{cubes.data(), static_cast<uint32_t>(cubes.size()),
        fps ? -1 : selected_render_index,
        focus.x, focus.y, focus.z, verify_pixels ? 1u : 0u,
        fps ? 1u : 0u,
        camera_pose ? camera_pose->yaw : (fps ? fps->yaw() : 0.f),
        camera_pose ? camera_pose->pitch : (fps ? fps->pitch() : 0.f),
        fps ? fps->recoil_amount() : 0.f,
        fps ? static_cast<uint32_t>(fps->health()) : 0u,
        fps && show_fps_overlay ? static_cast<uint32_t>(fps->maximum_health()) : 0u,
        fps ? static_cast<uint32_t>(fps->ammunition()) : 0u,
        fps ? static_cast<uint32_t>(fps->magazine_size()) : 0u,
        paused ? 1u : 0u,
        camera_pose ? 1u : 0u,
        camera_pose ? camera_pose->roll : 0.f,
        camera_pose ? camera_pose->fov_y_degrees : 45.f,
        camera_pose ? camera_pose->near_plane : 0.1f,
        camera_pose ? camera_pose->far_plane :
            (scene.version>=3 ? 1500.f : 250.f)};
    // Optional backend-native analytic overlay. External ABI 5 providers
    // without this capability keep the transient geometry fallback above.
    // Explicitly disable on every non-editor / hidden-grid submission so
    // provider state cannot leak between Editor and Player frames.
    if(state->editor_grid_api) {
        NorthStarRenderEditorGridSettings settings{};
        settings.abi_version=NORTHSTARCPP_RENDER_EDITOR_GRID_ABI;
        settings.enabled=(gizmo && gizmo->show_grid && camera_pose && !fps)?1u:0u;
        if(settings.enabled) {
            auto const layout=editor_grid::build(
                *camera_pose,gizmo->grid_width,gizmo->grid_height);
            settings.minor_step=layout.minor_step;
            settings.opacity=.92f;
            settings.fade_start=std::max(layout.radius*.5f,35.f);
            settings.fade_end=std::max(layout.radius*1.7f,
                                      settings.fade_start+10.f);
        } else {
            settings.minor_step=1.f;
            settings.opacity=0.f;
            settings.fade_start=1.f;
            settings.fade_end=2.f;
        }
        if(!state->editor_grid_api->set_grid(state->renderer,&settings))
            throw state->module->error("Cannot configure analytic editor grid");
    }
    // Viewpoint-dependent environment is evaluated after the final camera
    // pose (including collision correction). Qt Editor and Player consume
    // the same profile. Uniforms update without sky-atlas re-upload.
    if(camera_pose && state->sky_environment.settings().enabled &&
       state->sky_environment.volumes().size()) {
        auto& environment=state->sky_environment;
        SkyWorldPoint const point{camera_pose->position.x,
                                  camera_pose->position.y,
                                  camera_pose->position.z};
        auto const previous=environment.observer();
        const auto dx=point.x-previous.x;
        const auto dy=point.y-previous.y;
        const auto dz=point.z-previous.z;
        if(dx*dx+dy*dy+dz*dz>0.0025) {
            environment.set_observer(point);
            if(supports_gpu_sky())set_sky_environment(environment);
        }
    }
    const auto qa_pre_lights=qa_render_breakdown?RenderClock::now():qa_post_materials;
    auto scene_lights=northstarcpp::render::scene_render_lights(
        scene,std::getenv("NORTHSTARCPP_QA_DISABLE_LIGHT_DECODE_CACHE")?
            nullptr:&state->light_decode_cache);
    const auto qa_after_light_decode=qa_render_breakdown?
        RenderClock::now():qa_pre_lights;
    if(state->triangle_api && state->sky_environment.settings().enabled)
      for(auto const& strike:state->sky_environment.lightning_strikes()) {
        auto const bolt=build_sky_lightning_bolt(strike,
            {focus.x,focus.y,focus.z},
            state->sky_environment.wind_frame().seconds);
        if(bolt.visible && mesh_vertices.size()<=300000u &&
           bolt.triangles.size()<=300000u-mesh_vertices.size())
            for(auto const& v:bolt.triangles)
                mesh_vertices.push_back({v.x,v.y,v.z,v.rgb});
    }
    // The common engine.sky clock controls world illumination as well as
    // celestial texture placement. Shader providers see the same directional
    // sun and ambient sky tags; individual games may still author local lights.
    if(state->sky_environment.settings().enabled) {
        auto const sky=state->sky_environment.snapshot();
        if(sky.settings.sun && sky.sun_direction.y>-.06f) {
            NorthStarRenderLight sunlight{};
            sunlight.position_range[3]=1.f;
            sunlight.color_intensity[0]=1.f;
            sunlight.color_intensity[1]=.92f;
            sunlight.color_intensity[2]=.80f;
            sunlight.color_intensity[3]=float(
                (0.08+.92*sky.daylight)*sky.settings.sun_intensity*2.);
            sunlight.direction_cone[0]=-sky.sun_direction.x;
            sunlight.direction_cone[1]=-sky.sun_direction.y;
            sunlight.direction_cone[2]=-sky.sun_direction.z;
            sunlight.direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
            scene_lights.push_back(sunlight);
        }
        if(sky.settings.moon && sky.moon_direction.y>0.f &&
           sky.daylight<.25) {
            NorthStarRenderLight moonlight{};
            moonlight.position_range[3]=1.f;
            moonlight.color_intensity[0]=.38f;
            moonlight.color_intensity[1]=.50f;
            moonlight.color_intensity[2]=.75f;
            moonlight.color_intensity[3]=float(
                sky.settings.moon_intensity*sky.moon_illumination*
                (1.-sky.daylight)*.45);
            moonlight.direction_cone[0]=-sky.moon_direction.x;
            moonlight.direction_cone[1]=-sky.moon_direction.y;
            moonlight.direction_cone[2]=-sky.moon_direction.z;
            moonlight.direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
            scene_lights.push_back(moonlight);
        }
        // The same weather flash drives cloud radiance and the scene light
        // buffer. No second lightning clock exists in render providers.
        if(sky.lightning_flash>.005) {
            NorthStarRenderLight flash{};
            flash.position_range[3]=1.f;
            flash.color_intensity[0]=.68f;
            flash.color_intensity[1]=.81f;
            flash.color_intensity[2]=1.f;
            flash.color_intensity[3]=float(sky.lightning_flash*4.6);
            flash.direction_cone[0]=-.25f;
            flash.direction_cone[1]=- .95f;
            flash.direction_cone[2]=-.20f;
            flash.direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
            scene_lights.push_back(flash);
        }
        for(auto const& strike:state->sky_environment.lightning_strikes()) {
            const auto age=state->sky_environment.wind_frame().seconds-strike.time_seconds;
            if(!strike.id || !strike.resolved || age<0. || age>=.38)continue;
            NorthStarRenderLight impact{};
            impact.position_range[0]=float(strike.position.x);
            impact.position_range[1]=float(strike.position.y+1.);
            impact.position_range[2]=float(strike.position.z);
            impact.position_range[3]=75.f;
            impact.color_intensity[0]=.73f;
            impact.color_intensity[1]=.86f;
            impact.color_intensity[2]=1.f;
            impact.color_intensity[3]=float(22.*(1.-age/.38));
            impact.direction_cone[3]=NORTHSTARCPP_LIGHT_POINT_TAG;
            scene_lights.push_back(impact);
        }
        NorthStarRenderLight ambient{};
        ambient.position_range[3]=1.f;
        ambient.color_intensity[0]=float(.05+.27*sky.daylight);
        ambient.color_intensity[1]=float(.07+.35*sky.daylight);
        ambient.color_intensity[2]=float(.13+.46*sky.daylight);
        ambient.color_intensity[3]=1.f;
        ambient.direction_cone[1]=1.f;
        ambient.direction_cone[3]=NORTHSTARCPP_LIGHT_SKY_TAG;
        scene_lights.push_back(ambient);
    }
    viewport_detail::filter_preview_lights(scene_lights,state->preview_settings);
    // Flash light joins authored and sky lighting through the same provider
    // contract, with a strict budget and no scene-object side effects.
    if(weapon_fx && state->lights_api)
        viewport_detail::append_weapon_flash_lights(
            scene_lights,weapon_fx->visuals());
    viewport_detail::apply_legacy_d3d11_light_budget(
        scene_lights,focus,state->module->provider()=="d3d11");
    if(collect_pick) {
        pick_cube_entities.resize(cubes.size(),0); // debug/HLOD/gizmo are not actors
        if(pick_triangles.size()%3 ||
           pick_triangles.size()+cubes.size()*36u>200000u ||
           state->asset_stats.invalid_meshes)
            pick_complete=false;
    }
    const auto qa_r3=qa_render_breakdown?RenderClock::now():qa_r2;
    if(qa_render_breakdown) {
        static unsigned qa_hlod_frames=0;
        if(++qa_hlod_frames<=3u || qa_hlod_frames%30u==0) {
            const auto elapsed=[](auto a,auto b) {
                return std::chrono::duration<double,std::milli>(b-a).count();
            };
            std::fprintf(stderr,
                "[QA] [render.world_subphases] frame=%u hlod=%.3f"
                " hlod_preload=%.3f hlod_draw=%.3f post_hlod=%.3f\n",
                qa_hlod_frames,elapsed(qa_r2,qa_hlod_complete),
                elapsed(qa_r2,qa_hlod_preload_done),
                elapsed(qa_hlod_preload_done,qa_hlod_complete),
                elapsed(qa_hlod_complete,qa_r3));
            std::fprintf(stderr,
                "[QA] [render.world_detail] frame=%u overlays=%.3f terrain=%.3f"
                " materials=%.3f world_ui=%.3f lights=%.3f\n",
                qa_hlod_frames,elapsed(qa_hlod_complete,qa_pre_terrain),
                elapsed(qa_pre_terrain,qa_post_terrain),
                elapsed(qa_post_terrain,qa_post_materials),
                elapsed(qa_post_materials,qa_pre_lights),
                elapsed(qa_pre_lights,qa_r3));
            std::fprintf(stderr,
                "[QA] [render.light_detail] frame=%u decode=%.3f"
                " modifiers=%.3f count=%zu\n",
                qa_hlod_frames,elapsed(qa_pre_lights,qa_after_light_decode),
                elapsed(qa_after_light_decode,qa_r3),scene_lights.size());
        }
    }
    FrameContext frame_context{scene_lights,surface_ids,gpu_skinned_batches,frame,
        collect_pick,pick_complete,needs_material_v2,fps!=nullptr};
    if(!submit_gpu_frame(frame_context)) {
        if(state->module->provider()!="d3d12")
            throw state->module->error("Cannot render frame");
        state->fallback_to_d3d11();
        if(!submit_gpu_frame(frame_context))throw state->module->error("Cannot render frame after D3D12 fallback");
    }
    if(qa_render_breakdown) {
        static unsigned frame_count=0;
        const auto finished=RenderClock::now();
        const auto ms=[](auto a,auto b) {
            return std::chrono::duration<double,std::milli>(b-a).count();
        };
        // A periodic log misses the exact streaming frames which cause
        // 1% low spikes; record every anomalously slow render submission.
        if(++frame_count<=3 || frame_count%30==0 ||
           ms(qa_r0,finished)>50.0) {
            std::fprintf(stderr,
                "[QA] [render.breakdown] frame=%u objects=%zu setup=%.3f"
                " object_loop=%.3f world_pass=%.3f submit=%.3f\n",
                frame_count,scene.objects.size(),ms(qa_r0,qa_r1),
                ms(qa_r1,qa_r2),ms(qa_r2,qa_r3),ms(qa_r3,finished));
            std::fprintf(stderr,
                "[QA] [render.pending_meshes] frame=%u unique_checks=%zu"
                " duplicate_skips=%zu fs_security_ms=%.3f"
                " resident_cache_entries=%zu\n",
                frame_count,qa_native_unique_checks,qa_native_pending_skips,
                qa_native_path_ms,state->cached_meshes.size());
            std::fprintf(stderr,
                "[QA] [render.geometry] frame=%u rigid_draws=%zu"
                " cpu_material_vertices=%zu material_batches=%zu"
                " cpu_cache_hits=%zu cpu_cache_vertices=%zu\n",
                frame_count,rigid_draws.size(),material_vertex_total,
                gpu_materials.size(),state->preview_frame_hits,
                state->preview_frame_vertices);
        }
    }
    const auto qa_after_submit=qa_render_breakdown?
        RenderClock::now():RenderClock::time_point{};
    double qa_rigid_retire_ms=0.;
    std::size_t qa_rigid_retire_count=0;
    // Evict obsolete immutable D3D12 VBs/IBs after the current GPU frame
    // was submitted. The provider checks current draws and waits for its
    // queue fence once per batch before releasing GPU allocations.
    if(streaming && state->rigid_api && state->rigid_residency_api) {
        std::vector<std::uint64_t> stale_keys;
        std::vector<std::string> stale_paths;
        std::unordered_set<std::uint64_t> submitted_meshes;
        submitted_meshes.reserve(rigid_draws.size());
        for(auto const& instance:rigid_draws)
            submitted_meshes.insert(instance.mesh_key);
        bool const sector_unloaded=std::any_of(
            scene_world->cell_transitions().begin(),
            scene_world->cell_transitions().end(),
            [](SceneCellTransition const& t){return !t.loaded;});
        for(auto const& path:state->uploaded_rigid_meshes) {
            auto const key=std::uint64_t(std::hash<std::string>{}(path))|1ull;
            if(submitted_meshes.count(key)) {
                state->rigid_inactive_frames.erase(path);
                continue;
            }
            auto& idle=state->rigid_inactive_frames[path];
            if(idle<60)++idle;
            // Avoid mesh upload/eviction thrashing near view boundaries.
            if(!sector_unloaded && idle<60)continue;
            stale_keys.push_back(key);
            stale_paths.push_back(path);
            if(stale_keys.size()>=32)break; // bounded retirement per frame
        }
        if(!stale_keys.empty()) {
            const auto qa_retire_start=qa_render_breakdown?
                RenderClock::now():RenderClock::time_point{};
            qa_rigid_retire_count=stale_keys.size();
            const bool released=state->rigid_residency_api->release_meshes(
                state->renderer,stale_keys.data(),std::uint32_t(stale_keys.size()));
            if(qa_render_breakdown)
                qa_rigid_retire_ms=std::chrono::duration<double,std::milli>(
                    RenderClock::now()-qa_retire_start).count();
            if(released) {
                for(auto const& path:stale_paths) {
                    state->uploaded_rigid_meshes.erase(path);
                    state->rigid_inactive_frames.erase(path);
                }
            } else {
                northstarcpp::diagnostics::console::logf("[WARN] [scene.gpu] D3D12 mesh retirement rejected: %s\n",
                             state->module->error("GPU residency").what());
            }
        }
    }
    state->active_mesh_residency.clear();
    if(qa_render_breakdown) {
        static unsigned qa_post_frame=0;
        if(++qa_post_frame<=3 || qa_post_frame%30==0)
            std::fprintf(stderr,
                "[QA] [render.post_submit] frame=%u post_ms=%.3f"
                " retired=%zu gpu_retire_wait_ms=%.3f gpu_meshes=%zu\n",
                qa_post_frame,
                std::chrono::duration<double,std::milli>(
                    RenderClock::now()-qa_after_submit).count(),
                qa_rigid_retire_count,qa_rigid_retire_ms,
                state->uploaded_rigid_meshes.size());
    }
    if(visibility_pass) {
        auto const counters=visibility_pass->counters();
        diagnostics::FrameProfileScope::record_visibility_current(
            counters.tested,counters.culled);
    }
    // Profiling is explicitly opt-in: the stable timing ABI waits for GPU
    // completion and would otherwise stall every production frame.
    static bool const gpu_profile_enabled=[] {
        auto const* flag=std::getenv("NORTHSTARCPP_SCENE_GPU_PROFILE");
        return flag && flag[0]=='1';
    }();
    if(gpu_profile_enabled && scene_world) {
        try {
            auto const gpu=gpu_frame_timing();
            if(gpu && gpu->total_gpu_ms<10000.0) {
                std::optional<std::uint64_t> rigid_bytes;
                if(auto const rigid=rigid_gpu_stats())
                    rigid_bytes=rigid->resident_geometry_bytes;
                auto& profiler=scene_world->cost_profiler();
                (void)profiler.record_gpu(profiler.newest_sequence(),
                    std::uint64_t(gpu->total_gpu_ms*1000.0),rigid_bytes);
            }
        }catch(std::exception const& e) {
            static bool warned=false;
            if(!warned) {
                northstarcpp::diagnostics::console::logf("[WARN] [scene.profiler] GPU sample: %s\n",e.what());
                warned=true;
            }
        }
    }
}


} // namespace northstarcpp
