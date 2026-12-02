// NorthStarCpp
// Author: Kayla Verner
// Updated: 2026

#include <northstarcpp/physics.hpp>
#include <northstarcpp/endorphin_impact_policy.hpp>
#include <northstarcpp/endorphin_fixed_controller.hpp>
#include <map>
#include "../shared/console_diagnostics.hpp"
#include <northstarcpp/player_controller.hpp>
#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/player_animation_controller.hpp>
#include <northstarcpp/scene_pawn.hpp>
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/collision_mesh.hpp>
#include <northstarcpp/collision_hulls.hpp>
#include <northstarcpp/scene_world.hpp>
#include <northstarcpp/ecs.hpp>
#include <northstarcpp/physics_plugin.h>
#include <northstarcpp/physics_clock_plugin.h>
#include <northstarcpp/physics_support_motion_plugin.h>
#include <northstarcpp/physics_rebase_plugin.h>
#include <northstarcpp/core/ecs_rebase_participant.hpp>
#include <northstarcpp/physics_terrain_streaming_api.h>
#include <northstarcpp/physics_surface.hpp>
#include "module_loader.hpp"
#include "physics_residency_guards.hpp"
#include "character_motor_provider_bridge.hpp"
// Collision authoring contract is provided by <northstarcpp/collision_authoring.hpp>.

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>
#include <unordered_set>
#include <unordered_map>
#include <deque>
#include <mutex>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace northstarcpp {

struct PhysicsScene::State {
    SkyWindFrame world_wind{};
    bool wind_enabled=false;
    std::vector<Vector3> previous_wind_positions;
    float previous_wind_dt=0.f;
    std::unordered_map<std::size_t,SkyWindBodyResponse> wind_responses;
    explicit State(Scene const& source)
        : snapshot(source), authored_snapshot(source), poses(source.objects.size()),
          authored_count(source.objects.size())
    {
        validate_scene(snapshot);
        for (auto const& object : snapshot.objects)
            if (object.node.id) used_ids.insert(object.node.id);
        controller.auto_possess(snapshot);
        initialize_player_attachments();
        ecs.load(snapshot);
        rebase_api = module.query_extension<NorthStarPhysicsRebaseApi>(
            NORTHSTARCPP_PHYSICS_REBASE_ABI);
        support_motion_api=module.query_extension<NorthStarPhysicsSupportMotionApi>(
            NORTHSTARCPP_PHYSICS_SUPPORT_MOTION_ABI);
        if(support_motion_api &&
           (support_motion_api->abi_version!=NORTHSTARCPP_PHYSICS_SUPPORT_MOTION_ABI ||
            support_motion_api->size<sizeof(NorthStarPhysicsSupportMotionApi) ||
            !support_motion_api->support_velocity))
            support_motion_api=nullptr;
        clock_api = module.query_extension<NorthStarPhysicsClockApi>(
            NORTHSTARCPP_PHYSICS_CLOCK_ABI);
        if(clock_api && (clock_api->abi_version!=NORTHSTARCPP_PHYSICS_CLOCK_ABI ||
            clock_api->size<sizeof(NorthStarPhysicsClockApi) ||
            !clock_api->completed_ticks || !clock_api->fixed_step_seconds))
            clock_api=nullptr;
        residency_api = module.query_extension<NorthStarPhysicsResidencyApi>(
            NORTHSTARCPP_PHYSICS_RESIDENCY_MODULE_ABI);
        if (!residency_api) {
            auto const query = module.symbol<NorthStarPhysicsGetResidencyApi>(
                "northstar_physics_get_residency_api");
            auto const* candidate = query ? query(NORTHSTARCPP_PHYSICS_RESIDENCY_ABI) : nullptr;
            if (candidate && valid_api(*candidate))
                residency_api = candidate;
        }
        runtime_api = module.query_extension<NorthStarPhysicsRuntimeApi>(
            NORTHSTARCPP_PHYSICS_RUNTIME_MODULE_ABI);
        if (!runtime_api) {
            auto const query = module.symbol<NorthStarPhysicsGetRuntimeApi>(
                "northstar_physics_get_runtime_api");
            auto const* candidate = query ? query(NORTHSTARCPP_PHYSICS_RUNTIME_ABI) : nullptr;
            if (candidate && candidate->abi_version == NORTHSTARCPP_PHYSICS_RUNTIME_ABI &&
                candidate->add_body && candidate->remove_body)
                runtime_api = candidate;
        }
        body_orientation_api = module.query_extension<NorthStarPhysicsBodyOrientationApi>(
            NORTHSTARCPP_PHYSICS_BODY_ORIENTATION_MODULE_ABI);
        if(body_orientation_api &&
           (body_orientation_api->abi_version!=NORTHSTARCPP_PHYSICS_BODY_ORIENTATION_ABI ||
            !body_orientation_api->rotate_dynamic))
            body_orientation_api=nullptr;
        collider_api = module.query_extension<NorthStarPhysicsColliderApi>(
            NORTHSTARCPP_PHYSICS_COLLIDER_MODULE_ABI);
        if (!collider_api) {
            auto const query = module.symbol<NorthStarPhysicsGetColliderApi>(
                "northstar_physics_get_collider_api");
            auto const* candidate = query ? query(NORTHSTARCPP_PHYSICS_COLLIDER_ABI) : nullptr;
            if (candidate && candidate->abi_version==NORTHSTARCPP_PHYSICS_COLLIDER_ABI &&
                candidate->configure)
                collider_api = candidate;
        }
        surface_api = module.query_extension<NorthStarPhysicsSurfaceApi>(
            NORTHSTARCPP_PHYSICS_SURFACE_MODULE_ABI);
        if(!surface_api) {
            auto const query=module.symbol<NorthStarPhysicsGetSurfaceApi>(
                "northstar_physics_get_surface_api");
            auto const* candidate=query?query(NORTHSTARCPP_PHYSICS_SURFACE_ABI):nullptr;
            if(candidate && candidate->abi_version==NORTHSTARCPP_PHYSICS_SURFACE_ABI &&
               candidate->set_triangle_materials &&
               candidate->add_static_mesh_materials &&
               candidate->sweep_sphere_surface)
                surface_api=candidate;
        }
        mesh_api = module.query_extension<NorthStarPhysicsMeshApi>(
            NORTHSTARCPP_PHYSICS_MESH_MODULE_ABI);
        cooked_hulls_api=module.query_extension<NorthStarPhysicsCookedHullsApi>(
            NORTHSTARCPP_PHYSICS_COOKED_HULLS_MODULE_ABI);
        body_material_api=module.query_extension<NorthStarPhysicsBodyMaterialApi>(
            NORTHSTARCPP_PHYSICS_BODY_MATERIAL_MODULE_ABI);
        response_api=module.query_extension<NorthStarPhysicsResponseApi>(
            NORTHSTARCPP_PHYSICS_RESPONSE_MODULE_ABI);
        channels_api=module.query_extension<NorthStarPhysicsChannelsApi>(
            NORTHSTARCPP_PHYSICS_CHANNELS_MODULE_ABI);
        character_api = module.query_extension<NorthStarPhysicsCharacterApi>(
            NORTHSTARCPP_PHYSICS_CHARACTER_MODULE_ABI);
        ai_motor_api=module.query_extension<NorthStarPhysicsAiMotorApi>(
            NORTHSTARCPP_PHYSICS_AI_MOTOR_MODULE_ABI);
        root_motion_api=module.query_extension<NorthStarPhysicsRootMotionApi>(
            NORTHSTARCPP_PHYSICS_ROOT_MOTION_MODULE_ABI);
        terrain_surface_api=module.query_extension<NorthStarPhysicsTerrainSurfaceApi>(
            NORTHSTARCPP_PHYSICS_TERRAIN_SURFACE_MODULE_ABI);
        terrain_api=module.query_extension<NorthStarPhysicsTerrainApi>(
            NORTHSTARCPP_PHYSICS_TERRAIN_MODULE_ABI);
        if(!terrain_api){
            auto const query=module.symbol<NorthStarPhysicsGetTerrainApi>(
                "northstar_physics_get_terrain_api");
            auto const* candidate=query?query(NORTHSTARCPP_PHYSICS_TERRAIN_ABI):nullptr;
            if(candidate && candidate->abi_version==NORTHSTARCPP_PHYSICS_TERRAIN_ABI &&
               candidate->upsert && candidate->remove && candidate->resident_count && candidate->commit)
                terrain_api=candidate;
        }
        vehicle_api = module.query_extension<NorthStarPhysicsVehicleApi>(
            NORTHSTARCPP_PHYSICS_VEHICLE_MODULE_ABI);
        vehicle_occupants_api=module.query_extension<NorthStarPhysicsVehicleOccupantsApi>(
            NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_MODULE_ABI);
        vehicle_frame_api=module.query_extension<NorthStarPhysicsVehicleFrameApi>(
            NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_MODULE_ABI);
        impacts_api=module.query_extension<NorthStarPhysicsImpactsApi>(
            NORTHSTARCPP_PHYSICS_IMPACTS_MODULE_ABI);
        ragdoll_api=module.query_extension<NorthStarPhysicsRagdollApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_MODULE_ABI);
        recovery_probe_api=module.query_extension<NorthStarPhysicsRecoveryProbeApi>(
            NORTHSTARCPP_PHYSICS_RECOVERY_PROBE_MODULE_ABI);
        ragdoll_audit_api=module.query_extension<NorthStarPhysicsRagdollAuditApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_AUDIT_MODULE_ABI);
        fixed_callback_api=module.query_extension<NorthStarPhysicsFixedCallbackApi>(
            NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_MODULE_ABI);
        if(fixed_callback_api&&(fixed_callback_api->abi_version!=NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_ABI||
            fixed_callback_api->size<sizeof(NorthStarPhysicsFixedCallbackApi)||!fixed_callback_api->set))
            fixed_callback_api=nullptr;
        ragdoll_step_api=module.query_extension<NorthStarPhysicsRagdollStepApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_STEP_MODULE_ABI);
        if(ragdoll_step_api&&!valid_api(*ragdoll_step_api))ragdoll_step_api=nullptr;
        ragdoll_contact_api=module.query_extension<NorthStarPhysicsRagdollContactApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_CONTACT_MODULE_ABI);
        if(ragdoll_contact_api&&!valid_api(*ragdoll_contact_api))ragdoll_contact_api=nullptr;
        ragdoll_geometry_api=module.query_extension<NorthStarPhysicsRagdollGeometryApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_GEOMETRY_MODULE_ABI);
        if(ragdoll_geometry_api&&!valid_api(*ragdoll_geometry_api))ragdoll_geometry_api=nullptr;
        active_ragdoll_api=module.query_extension<NorthStarPhysicsActiveRagdollApi>(
            NORTHSTARCPP_PHYSICS_ACTIVE_RAGDOLL_MODULE_ABI);
        if(active_ragdoll_api&&!valid_api(*active_ragdoll_api))active_ragdoll_api=nullptr;
        ragdoll_dynamics_api=module.query_extension<NorthStarPhysicsRagdollDynamicsApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_MODULE_ABI);
        if(ragdoll_dynamics_api&&
           (ragdoll_dynamics_api->abi_version!=NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_ABI ||
            ragdoll_dynamics_api->size<sizeof(NorthStarPhysicsRagdollDynamicsApi)||
            !ragdoll_dynamics_api->impulse_at))ragdoll_dynamics_api=nullptr;
        ragdoll_motor_api=module.query_extension<NorthStarPhysicsRagdollMotorApi>(
            NORTHSTARCPP_PHYSICS_RAGDOLL_MOTOR_MODULE_ABI);
        if(impacts_api &&
           (impacts_api->abi_version!=NORTHSTARCPP_PHYSICS_IMPACTS_ABI ||
            impacts_api->size<sizeof(NorthStarPhysicsImpactsApi) ||
            !impacts_api->drain))
            impacts_api=nullptr;
        if(ragdoll_motor_api && !valid_api(*ragdoll_motor_api))
            ragdoll_motor_api=nullptr;
        if(ragdoll_api &&
           (ragdoll_api->abi_version!=NORTHSTARCPP_PHYSICS_RAGDOLL_ABI ||
            ragdoll_api->size<sizeof(NorthStarPhysicsRagdollApi) ||
            !ragdoll_api->create || !ragdoll_api->destroy ||
            !ragdoll_api->read || !ragdoll_api->impulse))
            ragdoll_api=nullptr;
        if(vehicle_occupants_api &&
           (vehicle_occupants_api->abi_version!=NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_ABI ||
            vehicle_occupants_api->size<sizeof(NorthStarPhysicsVehicleOccupantsApi) ||
            !vehicle_occupants_api->attach ||
            !vehicle_occupants_api->exit ||
            !vehicle_occupants_api->attached))
            vehicle_occupants_api=nullptr;
        resident_mask.assign(snapshot.objects.size(),1);
        std::vector<NorthStarRigidBody> bodies;
        bodies.reserve(snapshot.objects.size());
        for (auto const& object : snapshot.objects)
            bodies.push_back({object.position.x, object.position.y, object.position.z,
                object.size,object.mass,
                controller.controlled_entity()==object.node.id ? 1u : 0u});
        world = api.create(bodies.data(), static_cast<uint32_t>(bodies.size()));
        if (!world)
            throw module.error("Cannot create physics world");
        try {
            for(std::size_t index=0;index<snapshot.objects.size();++index) {
                auto const& object=snapshot.objects[index];
                auto const custom=collision_authoring::lookup(snapshot,object.node.id);
                if(!custom && object.node.collision)continue;
                if(!collider_api)
                    throw std::runtime_error(
                        "Active physics provider does not support authored colliders");
                auto const settings=custom.value_or(
                    collision_authoring::defaults(object.size));
                NorthStarPhysicsCollider collider{
                    object.node.collision?1u:0u,
                    static_cast<std::uint32_t>(settings.shape)>=3u?0u:
                        static_cast<std::uint32_t>(settings.shape),
                    settings.dimensions.x,settings.dimensions.y,settings.dimensions.z,
                    settings.offset.x,settings.offset.y,settings.offset.z};
                if(!collider_api->configure(world,static_cast<std::uint32_t>(index),
                                           &collider))
                    throw module.error("Physics provider rejected authored collider");
                std::uint8_t responses[16]{};
                bool custom_responses=false;
                for(std::size_t i=0;i<16;++i) {
                    responses[i]=static_cast<std::uint8_t>(settings.responses[i]);
                    custom_responses|=responses[i]!=2;
                }
                if(channels_api) {
                    if(!channels_api->configure(world,std::uint32_t(index),
                            static_cast<std::uint32_t>(settings.object_type),responses,16))
                        throw module.error("Physics provider rejected custom channels");
                } else if(response_api) {
                    if(static_cast<std::uint32_t>(settings.object_type)>=6)
                        throw std::runtime_error("Physics provider lacks custom channels");
                    for(std::size_t n=6;n<16;++n)
                        if(responses[n]!=2)
                            throw std::runtime_error("Physics provider lacks custom channel responses");
                    if(!response_api->configure(world,std::uint32_t(index),
                            static_cast<std::uint32_t>(settings.object_type),responses))
                        throw module.error("Physics provider rejected collision response matrix");
                } else if(custom_responses) {
                    throw std::runtime_error(
                        "Physics provider lacks Block/Overlap/Ignore response matrix");
                } else if(settings.object_type!=collision_authoring::ObjectType::WorldStatic) {
                    if(!mesh_api ||
                       !mesh_api->set_object_type(world,std::uint32_t(index),
                           static_cast<std::uint32_t>(settings.object_type)))
                        throw std::runtime_error("Physics provider lacks Object Type support");
                }
                if(settings.shape==collision_authoring::Shape::ComplexMesh ||
                   settings.shape==collision_authoring::Shape::AutoConvex) {
                    if(settings.shape==collision_authoring::Shape::ComplexMesh &&
                       object.mass>0.f)
                        throw std::invalid_argument(
                            "Complex Mesh collision is static-only; use Auto Convex for dynamic");
                    auto mesh=collision_mesh::lookup(snapshot,object.node.id);
                    if(!mesh || mesh->source!=object.node.asset)
                        throw std::runtime_error(
                            "Collision mesh absent/stale; regenerate from the selected model");
                    if(!mesh_api)throw std::runtime_error(
                        "Physics provider lacks complex mesh collision extension");
                    bool loaded_cooked=false;
                    if(settings.shape==collision_authoring::Shape::AutoConvex &&
                       cooked_hulls_api) {
                        auto baked=collision_hulls::lookup(snapshot,object.node.id);
                        if(baked && baked->source==object.node.asset &&
                           baked->splits_num==settings.splits_num) {
                            std::vector<std::vector<float>> positions;
                            std::vector<NorthStarPhysicsCookedHull> descriptors;
                            positions.reserve(baked->hulls.size());
                            descriptors.reserve(baked->hulls.size());
                            for(auto const& hull:baked->hulls) {
                                positions.push_back(collision_hulls::transformed(
                                    hull,object,settings,true));
                                descriptors.push_back({positions.back().data(),
                                    std::uint32_t(positions.back().size()/3),
                                    hull.indices.data(),std::uint32_t(hull.indices.size())});
                            }
                            if(!cooked_hulls_api->configure_hulls(world,
                                std::uint32_t(index),descriptors.data(),
                                std::uint32_t(descriptors.size())))
                                throw module.error("Jolt rejected cached V-HACD hulls");
                            loaded_cooked=true;
                        }
                    }
                    if(!loaded_cooked) {
                        // Backward-compatibility only: previous scenes are cooked
                        // at runtime; regenerate to cache hulls and reduce startup.
                        auto xyz=collision_mesh::transform(*mesh,object,settings,true);
                        if(!mesh_api->configure_mesh(world,std::uint32_t(index),
                            static_cast<std::uint32_t>(settings.shape),
                            settings.splits_num,xyz.data(),std::uint32_t(xyz.size()/3),
                            mesh->indices.data(),std::uint32_t(mesh->indices.size())))
                            throw module.error("Physics provider failed mesh cooking");
                    }
                    if(!mesh->triangle_materials.empty() && surface_api &&
                       settings.shape==collision_authoring::Shape::ComplexMesh &&
                       !surface_api->set_triangle_materials(
                           world,static_cast<uint32_t>(index),
                           mesh->triangle_materials.data(),
                           static_cast<uint32_t>(mesh->triangle_materials.size())))
                        throw module.error("Physics provider rejected triangle materials");
                }
            }
            // Non-local Pawns need their CharacterMotor before the first
            // physics tick, including while waiting for a route or standing
            // without an AI intent. This also passes their authored tuning to
            // the provider instead of silently using its generic AI defaults.
            // A collision-channel label alone does not make an object a Pawn.
            for(std::size_t index=0;index<snapshot.objects.size();++index) {
                auto const& object=snapshot.objects[index];
                if(object.mass<=0.f ||
                   object.node.id==controller.controlled_entity() ||
                   !player_character::has_pawn(snapshot,object.node.id))continue;
                if(!character_api || !character_api->configure_motor)
                    throw std::runtime_error("Selected physics provider lacks CharacterMotor API");
                auto const tune=gameplay::motor_settings(snapshot,object.node.id);
                NorthStarPhysicsCharacterMotor motor{tune.walk_speed,tune.run_speed,
                    tune.jump_speed,tune.acceleration,tune.air_control,tune.gravity_scale};
                if(!character_api->configure_motor(world,std::uint32_t(index),&motor))
                    throw module.error("Physics provider rejected NPC CharacterMotor");
            }
            if(controller.possessed()) {
                if(!character_api || !character_api->set_sprinting)
                    throw std::runtime_error("Selected physics provider lacks Pawn API");
                auto const index=controller.controlled_index(snapshot);
                if(!index || *index>UINT32_MAX)
                    throw std::runtime_error("Pawn is absent from physics world");
                auto const tune=gameplay::motor_settings(snapshot,controller.controlled_entity());
                NorthStarPhysicsCharacterMotor motor{tune.walk_speed,tune.run_speed,
                    tune.jump_speed,tune.acceleration,tune.air_control,tune.gravity_scale};
                auto const outcome=gameplay::physics_bridge::transfer(
                    character_api,ai_motor_api,world,std::uint32_t(*index),motor,false);
                if(outcome!=gameplay::physics_bridge::Result::Ok)
                    throw module.error(gameplay::physics_bridge::message(outcome));
            }
            read_poses();
            initialize_player_animation();
        } catch (...) {
            api.destroy(world);
            throw;
        }
    }

    ~State() { api.destroy(world); }

    struct AttachedEntity {
        std::size_t child=0,parent=0;
        Vector3 offset{};
    };
    std::vector<AttachedEntity> player_attachments;
    void initialize_player_attachments() {
        std::unordered_map<std::uint64_t,std::size_t> index;
        index.reserve(snapshot.objects.size());
        for(std::size_t i=0;i<snapshot.objects.size();++i)
            index.emplace(snapshot.objects[i].node.id,i);
        for(std::size_t i=0;i<snapshot.objects.size();++i) {
            auto const& child=snapshot.objects[i];
            if(!child.node.parent)continue;
            auto found=index.find(child.node.parent);
            if(found==index.end()||
               !player_character::has_pawn(snapshot,child.node.parent))
                continue;
            if(player_blueprint::find(snapshot,child.node.id,
                    player_blueprint::camera_attachment_type)) {
                // Keep the authored camera offset and independent rig
                // position instead of forcing camera height from Pawn.
                auto const& pawn=snapshot.objects[found->second];
                player_attachments.push_back({i,found->second,
                    {child.position.x-pawn.position.x,
                     child.position.y-pawn.position.y,
                     child.position.z-pawn.position.z}});
            } else if(player_blueprint::find(snapshot,child.node.id,
                    player_character::motor_type)) {
                // CharacterMotor is its own logical Scene Entity. Its spatial
                // anchor follows the possessed Pawn, not a second physics body.
                player_attachments.push_back({i,found->second,{0.f,0.f,0.f}});
            } else if(player_blueprint::find(snapshot,child.node.id,
                    player_blueprint::mesh_type)) {
                auto const options=player_blueprint::mesh(snapshot,child.node.id);
                player_attachments.push_back({i,found->second,options.offset});
            }
        }
    }

    void initialize_player_animation() {
        player_animator.reset();
        animation_pawn_id=0;
        animation_mesh_id=0;
        if(!controller.possessed())return;
        auto const pawn=controller.controlled_entity();
        auto const links=player_blueprint::layout(snapshot,pawn);
        if(!links||!links->mesh)return;
        player_animator.emplace(player_blueprint::animation(snapshot,links->mesh));
        animation_pawn_id=pawn;
        animation_mesh_id=links->mesh;
    }

    void read_poses()
    {
        if (!api.read_poses(world, poses.data(), static_cast<uint32_t>(poses.size())))
            throw module.error("Cannot read physics poses");
        for (auto const& pose : poses) {
            if (!std::isfinite(pose.x) || !std::isfinite(pose.y) || !std::isfinite(pose.z) ||
                !std::all_of(std::begin(pose.rotation), std::end(pose.rotation),
                    [](float value) { return std::isfinite(value); }))
                throw module.error("Physics module returned an invalid pose");
        }
        for (std::size_t i = 0; i < poses.size(); ++i) {
            if (i >= authored_count && !runtime_alive[i - authored_count])
                continue;
            auto const& pose = poses[i];
            snapshot.objects[i].position = {pose.x, pose.y, pose.z};
            if (i < authored_count)
                authored_snapshot.objects[i].position = snapshot.objects[i].position;
        }
        // Camera and SkeletalMesh follow the Pawn's live physics pose.
        // Attachments are indexed at construction; no per-frame scene scans.
        for(auto const& attachment:player_attachments) {
            auto const& pawn=snapshot.objects[attachment.parent].position;
            auto const& delta=attachment.offset;
            auto const position=Vector3{pawn.x+delta.x,pawn.y+delta.y,pawn.z+delta.z};
            snapshot.objects[attachment.child].position=position;
            if(attachment.child<authored_count)
                authored_snapshot.objects[attachment.child].position=position;
        }
    }

    Scene snapshot;
    Scene authored_snapshot;
    std::size_t authored_count = 0;
    std::vector<uint8_t> runtime_alive;
    std::unordered_set<std::uint64_t> used_ids;
    std::vector<NorthStarBodyPose> poses;
    Module module{NORTHSTARCPP_CAPABILITY_PHYSICS};
    NorthStarPhysicsApi const& api = *module.query<NorthStarPhysicsApi>(NORTHSTARCPP_PHYSICS_ABI);
    EcsSceneRuntime ecs;
    NorthStarPhysicsRebaseApi const* rebase_api = nullptr;
    NorthStarPhysicsClockApi const* clock_api = nullptr;
    NorthStarPhysicsSupportMotionApi const* support_motion_api = nullptr;
    NorthStarPhysicsResidencyApi const* residency_api = nullptr;
    NorthStarPhysicsRuntimeApi const* runtime_api = nullptr;
    NorthStarPhysicsBodyOrientationApi const* body_orientation_api = nullptr;
    NorthStarPhysicsColliderApi const* collider_api = nullptr;
    NorthStarPhysicsMeshApi const* mesh_api = nullptr;
    NorthStarPhysicsCookedHullsApi const* cooked_hulls_api = nullptr;
    NorthStarPhysicsBodyMaterialApi const* body_material_api = nullptr;
    NorthStarPhysicsResponseApi const* response_api = nullptr;
    NorthStarPhysicsChannelsApi const* channels_api = nullptr;
    NorthStarPhysicsSurfaceApi const* surface_api = nullptr;
    NorthStarPhysicsTerrainApi const* terrain_api = nullptr;
    NorthStarPhysicsTerrainSurfaceApi const* terrain_surface_api = nullptr;
    NorthStarPhysicsVehicleApi const* vehicle_api = nullptr;
    NorthStarPhysicsVehicleOccupantsApi const* vehicle_occupants_api = nullptr;
    NorthStarPhysicsImpactsApi const* impacts_api = nullptr;
    NorthStarPhysicsRagdollApi const* ragdoll_api = nullptr;
    NorthStarPhysicsRecoveryProbeApi const* recovery_probe_api=nullptr;
    NorthStarPhysicsRagdollAuditApi const* ragdoll_audit_api=nullptr;
    NorthStarPhysicsFixedCallbackApi const* fixed_callback_api=nullptr;
    std::map<uint64_t,endorphin::FixedController> fixed_ragdolls;
    NorthStarPhysicsRagdollStepApi const* ragdoll_step_api=nullptr;
    NorthStarPhysicsRagdollContactApi const* ragdoll_contact_api=nullptr;
    NorthStarPhysicsRagdollGeometryApi const* ragdoll_geometry_api=nullptr;
    NorthStarPhysicsActiveRagdollApi const* active_ragdoll_api=nullptr;
    NorthStarPhysicsRagdollDynamicsApi const* ragdoll_dynamics_api = nullptr;
    NorthStarPhysicsRagdollMotorApi const* ragdoll_motor_api=nullptr;
    struct RagdollRoles {std::size_t parts;std::uint32_t camera=UINT32_MAX;};
    mutable std::unordered_map<std::uint64_t,RagdollRoles> ragdoll_roles;
    mutable std::unordered_set<std::uint64_t> ragdoll_start_requests;
    mutable std::unordered_set<std::uint64_t> ragdoll_getup_requests;
    NorthStarPhysicsVehicleFrameApi const* vehicle_frame_api = nullptr;
    NorthStarPhysicsCharacterApi const* character_api = nullptr;
    NorthStarPhysicsRootMotionApi const* root_motion_api = nullptr;
    NorthStarPhysicsAiMotorApi const* ai_motor_api = nullptr;
    gameplay::PlayerController controller;
    std::optional<player_animation::Controller> player_animator;
    std::uint64_t animation_pawn_id=0;
    std::uint64_t animation_mesh_id=0;
    std::unordered_set<std::uint32_t> native_vehicles;
    std::vector<uint8_t> resident_mask;
    // Persistent per-world scratch: no heap churn during physics streaming/contact polling.
    std::vector<physics_detail::VehicleResidencyGuard> vehicle_residency_guards;
    std::vector<NorthStarPhysicsContactEvent> contact_event_scratch;
    std::vector<NorthStarPhysicsImpactEvent> impact_event_scratch;
    std::deque<NorthStarPhysicsImpactEvent> preserved_impact_events;
    struct DeferredGroundProbe {
        std::uint64_t ticket;
        Vector3 start,end;
        std::uint32_t channel;
        std::size_t ignore;
    };
    mutable std::mutex root_motion_mutex;
    mutable Vector3 queued_root_motion{0.f,0.f,0.f};
    mutable float queued_root_seconds=0.f;
    mutable std::mutex ground_probe_mutex;
    std::deque<FootPlantEvent> foot_plant_events;
    std::deque<DeferredGroundProbe> ground_probe_pending;
    std::deque<std::pair<std::uint64_t,PhysicsGroundProbe>> ground_probe_completed;
    std::uint64_t next_probe_ticket=1;
    bool warned_ground_probe_provider=false;
    void* world = nullptr;
};

PhysicsScene::PhysicsScene(Scene const& source) : state(std::make_unique<State>(source)) {}
PhysicsScene::~PhysicsScene() = default;
Scene const& PhysicsScene::scene() const { return state->snapshot; }
std::string PhysicsScene::provider_name() const { return state->module.provider(); }
std::string PhysicsScene::provider_version() const { return state->module.version(); }

northstarcpp::math::float4x4 PhysicsScene::orientation(std::size_t index) const
{
    auto const& r = state->poses.at(index).rotation;
    using northstarcpp::math::float4;
    return {float4(r[0], r[1], r[2], 0.f), float4(r[3], r[4], r[5], 0.f),
        float4(r[6], r[7], r[8], 0.f), float4(0.f, 0.f, 0.f, 1.f)};
}

std::optional<math::float4x4> PhysicsScene::body_transform(
    std::size_t index) const {
    if(index>=state->poses.size() ||index>=state->snapshot.objects.size())
        return std::nullopt;
    if(index>=state->authored_count &&
       (index>=state->runtime_alive.size()||!state->runtime_alive[index]))
        return std::nullopt;
    auto pose=orientation(index);
    auto const& position=state->snapshot.objects[index].position;
    if(!std::isfinite(position.x)||!std::isfinite(position.y)||
       !std::isfinite(position.z))return std::nullopt;
    pose.elements[3][0]=position.x;
    pose.elements[3][1]=position.y;
    pose.elements[3][2]=position.z;
    return pose;
}

bool PhysicsScene::supports_scene_residency() const
{
    return state->residency_api!=nullptr;
}
bool PhysicsScene::supports_runtime_entities() const
{
    return state->runtime_api != nullptr;
}
bool PhysicsScene::supports_collision_response_matrix() const {
    return state->response_api!=nullptr;
}
std::vector<PhysicsContactEvent> PhysicsScene::poll_collision_events(
    std::size_t max_events) {
    if(max_events>4096)
        throw std::invalid_argument("Collision event drain exceeds safe budget");
    if(!state->response_api || !max_events)return {};
    auto& scratch=state->contact_event_scratch;
    if(scratch.size()<max_events)
        scratch.resize(max_events);
    auto const n=state->response_api->drain_events(state->world,scratch.data(),
        static_cast<std::uint32_t>(max_events));
    if(n>max_events)throw state->module.error("Physics response event count invalid");
    std::vector<PhysicsContactEvent> result;
    result.reserve(n);
    for(std::uint32_t i=0;i<n;++i)
        result.push_back({scratch[i].first_index,scratch[i].second_index,
                          scratch[i].phase,scratch[i].response});
    return result;
}

std::vector<NorthStarPhysicsImpactEvent> PhysicsScene::poll_estimated_impacts(
    std::size_t max_events) {
    if(max_events>1024u)
        throw std::invalid_argument("Too many estimated impact events requested");
    if(!state->impacts_api || max_events==0)return {};
    std::vector<NorthStarPhysicsImpactEvent> buffered;
    buffered.reserve(max_events);
    while(!state->preserved_impact_events.empty() &&
          buffered.size()<max_events) {
        buffered.push_back(state->preserved_impact_events.front());
        state->preserved_impact_events.pop_front();
    }
    if(buffered.size()==max_events)return buffered;
    auto& scratch=state->impact_event_scratch;
    if(scratch.size()<max_events)scratch.resize(max_events);
    auto const count=state->impacts_api->drain(state->world,scratch.data(),
        static_cast<std::uint32_t>(max_events-buffered.size()));
    if(count>max_events)throw state->module.error("Invalid Jolt impact event count");
    std::vector<NorthStarPhysicsImpactEvent> events=std::move(buffered);
    events.reserve(events.size()+count);
    for(std::uint32_t n=0;n<count;++n) {
        auto const& item=scratch[n];
        if(!std::isfinite(item.estimated_energy_j) ||
           item.estimated_energy_j<0.f ||
           item.estimated_energy_j>1.e11f ||
           !std::isfinite(item.estimated_normal_impulse_ns)||
           !std::isfinite(item.normal_approach_speed_mps))
            throw state->module.error("Non-finite Jolt impact estimate");
        events.push_back(item);
    }
    return events;
}
bool PhysicsScene::supports_ragdoll_motor() const noexcept {
    return state->ragdoll_api &&state->ragdoll_motor_api;
}
bool PhysicsScene::request_ragdoll(std::uint64_t actor) {
    if(!supports_ragdoll_motor() ||!actor ||
       actor!=state->controller.controlled_entity() ||
       ragdoll_motor_suspended(actor))return false;
    state->ragdoll_getup_requests.erase(actor);
    return state->ragdoll_start_requests.insert(actor).second;
}
bool PhysicsScene::ragdoll_requested(std::uint64_t actor) const noexcept {
    return state->ragdoll_start_requests.count(actor)!=0;
}
bool PhysicsScene::request_ragdoll_getup(std::uint64_t actor) {
    if(!ragdoll_motor_suspended(actor))return false;
    return state->ragdoll_getup_requests.insert(actor).second;
}
bool PhysicsScene::ragdoll_getup_requested(std::uint64_t actor) const noexcept {
    return state->ragdoll_getup_requests.count(actor)!=0;
}
void PhysicsScene::clear_ragdoll_request(std::uint64_t actor) const noexcept {
    state->ragdoll_start_requests.erase(actor);
    state->ragdoll_getup_requests.erase(actor);
}
bool PhysicsScene::suspend_ragdoll_motor(
    std::uint64_t actor,std::size_t index) const {
    if(!supports_ragdoll_motor() ||index>UINT32_MAX)return false;
    if(!state->ragdoll_motor_api->suspend(state->world,actor,
         static_cast<std::uint32_t>(index)))
        throw state->module.error("Cannot hand off Pawn to Jolt ragdoll");
    state->ragdoll_start_requests.erase(actor);
    return true;
}
bool PhysicsScene::restore_ragdoll_motor(std::uint64_t actor,
    std::size_t index,Vector3 feet_world) const {
    if(!supports_ragdoll_motor() ||index>UINT32_MAX)return false;
    if(!state->ragdoll_motor_api->restore(state->world,actor,
        static_cast<std::uint32_t>(index),feet_world.x,
        feet_world.y,feet_world.z))return false; // blocked clearance: retain ragdoll
    state->ragdoll_getup_requests.erase(actor);
    return true;
}
std::optional<Vector3> PhysicsScene::plan_ragdoll_getup(
    std::uint64_t actor,std::size_t index,Vector3 pelvis) const {
    if(!state->ragdoll_motor_api ||index>UINT32_MAX ||
       !std::isfinite(pelvis.x)||!std::isfinite(pelvis.y)||
       !std::isfinite(pelvis.z))return std::nullopt;
    float feet[3]{};
    if(!state->ragdoll_motor_api->plan_getup(state->world,actor,
         static_cast<std::uint32_t>(index),pelvis.x,pelvis.y,pelvis.z,feet))
        return std::nullopt;
    return Vector3{feet[0],feet[1],feet[2]};
}
bool PhysicsScene::set_ragdoll_recovery(
    std::uint64_t actor,bool enabled) const {
    if(enabled)stop_ragdoll_fixed_control(actor);
    if(!state->ragdoll_motor_api ||
       !state->ragdoll_motor_api->set_recovery(state->world,actor,
                                               enabled?1:0))
        return false;
    return true;
}
std::optional<NorthStarRagdollRecoveryProbe> PhysicsScene::probe_ragdoll_recovery(
    uint64_t actor,std::vector<NorthStarRagdollPartPose> const& parts) const {
    if(!state->recovery_probe_api||!actor||parts.empty()||parts.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS)
        return std::nullopt;
    NorthStarRagdollRecoveryProbe out{};
    if(!state->recovery_probe_api->probe(state->world,actor,parts.data(),uint32_t(parts.size()),&out))
        return std::nullopt;
    return out;
}
bool PhysicsScene::submit_ragdoll_recovery_pose(
    std::uint64_t actor,
    std::vector<NorthStarRagdollPartPose> const& parts) const {
    if(!state->ragdoll_motor_api ||!actor ||parts.empty() ||
       parts.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS)return false;
    return state->ragdoll_motor_api->submit_recovery_pose(
        state->world,actor,parts.data(),
        static_cast<std::uint32_t>(parts.size()))!=0;
}
bool PhysicsScene::ragdoll_motor_suspended(
    std::uint64_t actor) const noexcept {
    return state->ragdoll_motor_api &&
       state->ragdoll_motor_api->is_suspended(state->world,actor)!=0;
}
std::optional<std::vector<NorthStarRagdollContact>>
PhysicsScene::ragdoll_contacts(std::uint64_t actor) const {
    if(!state->ragdoll_contact_api||!ragdoll_part_count(actor))return std::nullopt;
    std::vector<NorthStarRagdollContact> out(NORTHSTARCPP_RAGDOLL_CONTACT_LIMIT);
    uint32_t count=0;
    if(!state->ragdoll_contact_api->read(state->world,actor,out.data(),
        static_cast<uint32_t>(out.size()),&count)||count>out.size())return std::nullopt;
    out.resize(count);return out;
}
bool PhysicsScene::start_ragdoll_fixed_control(uint64_t actor,endorphin::RigProfile const& profile,
    std::vector<NorthStarRagdollMotorTarget> const& reference,bool experimental) const {
    if(!supports_fixed_callback()||!std::isfinite(profile.active_seconds)||
       profile.active_seconds<=0||profile.active_seconds>10||
       profile.bodies.size()!=ragdoll_part_count(actor)||reference.size()!=profile.bodies.size()||
       state->fixed_ragdolls.count(actor))return false;
    endorphin::FixedController c;c.duration=profile.active_seconds;
    c.experimental=experimental;c.reference=reference;c.limbs=profile.support_limbs;
    for(auto const& body:profile.bodies)c.parents.push_back(body.parent);
    if(c.parents.empty()||c.parents[0]!=UINT32_MAX)return false;
    for(std::size_t i=1;i<c.parents.size();++i)if(c.parents[i]>=i)return false;
    state->fixed_ragdolls.emplace(actor,std::move(c));return true;
}
bool PhysicsScene::ragdoll_fixed_control_active(uint64_t actor) const noexcept {
    auto it=state->fixed_ragdolls.find(actor);
    return it!=state->fixed_ragdolls.end()&&!it->second.done;
}
void PhysicsScene::stop_ragdoll_fixed_control(uint64_t actor) const {
    auto it=state->fixed_ragdolls.find(actor);
    if(it==state->fixed_ragdolls.end())return;
    it->second.stop(*this,actor);
    state->fixed_ragdolls.erase(it);
}
std::optional<std::vector<NorthStarRagdollJointAudit>> PhysicsScene::ragdoll_joint_audit(uint64_t actor) const {
    auto count=ragdoll_part_count(actor);
    if(!state->ragdoll_audit_api||count<2)return std::nullopt;
    std::vector<NorthStarRagdollJointAudit> out(count-1);
    if(!state->ragdoll_audit_api->read(state->world,actor,out.data(),uint32_t(out.size())))return std::nullopt;
    return out;
}
bool PhysicsScene::supports_fixed_callback() const noexcept {
    return state->fixed_callback_api!=nullptr;
}
bool PhysicsScene::set_fixed_callback(NorthStarPhysicsFixedCallback callback,void* context) const {
    return state->fixed_callback_api&&state->fixed_callback_api->set(state->world,callback,context)!=0;
}
bool PhysicsScene::set_ragdoll_step_servo(uint64_t actor,bool enabled) const {
    return state->ragdoll_step_api&&ragdoll_part_count(actor)&&
        state->ragdoll_step_api->servo(state->world,actor,enabled?1u:0u)!=0;
}
std::optional<NorthStarRagdollStepSite> PhysicsScene::ragdoll_step_site(
    uint64_t actor,uint32_t terminal,Vector3 ground) const {
    if(!state->ragdoll_step_api||terminal>=ragdoll_part_count(actor))return std::nullopt;
    float p[3]{ground.x,ground.y,ground.z};NorthStarRagdollStepSite out{};
    if(!state->ragdoll_step_api->site(state->world,actor,terminal,p,&out)||
       out.clearance<=0.f)return std::nullopt;
    return out;
}
bool PhysicsScene::supports_ragdoll_geometry() const noexcept {
    return state->ragdoll_geometry_api!=nullptr;
}
bool PhysicsScene::create_ragdoll_geometry(std::uint64_t actor,
    std::vector<NorthStarRagdollPart> const& parts,
    std::vector<NorthStarRagdollGeometry> const& geometry) const {
    if(!state->ragdoll_geometry_api||!actor||parts.size()<2||
       parts.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS||parts.size()!=geometry.size())return false;
    if(!state->ragdoll_geometry_api->create(state->world,actor,parts.data(),geometry.data(),
        static_cast<std::uint32_t>(parts.size())))
        throw state->module.error("Cannot create fitted ragdoll");
    state->ragdoll_roles[actor]={parts.size(),UINT32_MAX};return true;
}
std::optional<std::vector<NorthStarRagdollMassState>>
PhysicsScene::observe_ragdoll_mass(std::uint64_t actor) const {
    auto count=ragdoll_part_count(actor);
    if(!state->ragdoll_geometry_api||!count)return std::nullopt;
    std::vector<NorthStarRagdollMassState> out(count);
    if(!state->ragdoll_geometry_api->observe(state->world,actor,out.data(),
        static_cast<std::uint32_t>(count)))return std::nullopt;
    return out;
}
bool PhysicsScene::supports_active_ragdoll() const noexcept {
    return state->active_ragdoll_api!=nullptr;
}
bool PhysicsScene::configure_ragdoll_muscles(std::uint64_t actor,
    std::vector<NorthStarRagdollMuscle> const& muscles) const {
    if(!state->active_ragdoll_api||muscles.size()!=ragdoll_part_count(actor)||muscles.empty())return false;
    return state->active_ragdoll_api->configure(state->world,actor,muscles.data(),
        static_cast<std::uint32_t>(muscles.size()))!=0;
}
bool PhysicsScene::drive_ragdoll_muscles(std::uint64_t actor,
    std::vector<NorthStarRagdollMotorTarget> const& targets) const {
    if(!state->active_ragdoll_api||targets.size()!=ragdoll_part_count(actor)||targets.empty())return false;
    const bool ok=state->active_ragdoll_api->drive(state->world,actor,targets.data(),
        static_cast<std::uint32_t>(targets.size()))!=0;
    if(!ok)northstarcpp::diagnostics::console::logf(
        "[WARN] [engine.endorphin] %s\n",state->module.error("Muscle target rejected").what());
    return ok;
}
bool PhysicsScene::disable_ragdoll_muscles(std::uint64_t actor) const {
    return state->active_ragdoll_api&&state->active_ragdoll_api->disable(state->world,actor)!=0;
}
bool PhysicsScene::supports_ragdoll() const noexcept {
    return state->ragdoll_api!=nullptr;
}
bool PhysicsScene::create_ragdoll(std::uint64_t actor,
    std::vector<NorthStarRagdollPart> const& parts) const {
    if(!state->ragdoll_api)return false;
    if(!actor ||parts.size()<2 ||parts.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS)
        throw std::invalid_argument("Invalid ragdoll actor or part count");
    if(!state->ragdoll_api->create(state->world,actor,parts.data(),
            static_cast<std::uint32_t>(parts.size())))
        throw state->module.error("Cannot construct Jolt ragdoll");
    state->ragdoll_roles[actor]={parts.size(),UINT32_MAX};
    return true;
}
bool PhysicsScene::destroy_ragdoll(std::uint64_t actor) const {
    if(!state->ragdoll_api)return false;
    stop_ragdoll_fixed_control(actor);
    if(!state->ragdoll_api->destroy(state->world,actor))
        throw state->module.error("Cannot release Jolt ragdoll");
    state->ragdoll_roles.erase(actor);
    return true;
}
std::size_t PhysicsScene::ragdoll_part_count(std::uint64_t actor) const noexcept {
    const auto it=state->ragdoll_roles.find(actor);
    return it==state->ragdoll_roles.end()?0:it->second.parts;
}
bool PhysicsScene::set_ragdoll_camera_part(std::uint64_t actor,std::uint32_t part) const {
    auto it=state->ragdoll_roles.find(actor);
    if(it==state->ragdoll_roles.end()||part>=it->second.parts)return false;
    it->second.camera=part;return true;
}
std::optional<Vector3> PhysicsScene::ragdoll_camera_position(std::uint64_t actor) const {
    const auto it=state->ragdoll_roles.find(actor);
    if(it==state->ragdoll_roles.end()||it->second.camera>=it->second.parts)return std::nullopt;
    const auto pose=ragdoll_pose(actor,it->second.parts);
    if(!pose)return std::nullopt;
    const auto& p=(*pose)[it->second.camera].position;
    if(!std::isfinite(p[0])||!std::isfinite(p[1])||!std::isfinite(p[2]))return std::nullopt;
    return Vector3{p[0],p[1],p[2]};
}
std::optional<std::vector<NorthStarRagdollPartPose>>
PhysicsScene::ragdoll_pose(std::uint64_t actor,std::size_t parts) const {
    if(!state->ragdoll_api)return std::nullopt;
    if(!actor ||parts<2 ||parts>NORTHSTARCPP_RAGDOLL_MAX_PARTS)
        throw std::invalid_argument("Invalid ragdoll pose request");
    if(parts!=ragdoll_part_count(actor))
        throw std::invalid_argument("Ragdoll pose part count mismatch");
    std::vector<NorthStarRagdollPartPose> result(parts);
    if(!state->ragdoll_api->read(state->world,actor,result.data(),
            static_cast<std::uint32_t>(result.size())))
        throw state->module.error("Cannot read Jolt ragdoll pose");
    return result;
}
bool PhysicsScene::ragdoll_impulse_at(std::uint64_t actor,std::uint32_t part,
        Vector3 impulse,Vector3 point) {
    if(!state->ragdoll_dynamics_api)return false;
    float const j[3]={impulse.x,impulse.y,impulse.z};
    float const p[3]={point.x,point.y,point.z};
    if(!state->ragdoll_dynamics_api->impulse_at(state->world,actor,part,j,p))
        throw state->module.error("Cannot apply local ragdoll impulse");
    return true;
}
bool PhysicsScene::ragdoll_impulse(std::uint64_t actor,Vector3 impulse) {
    if(!state->ragdoll_api)return false;
    float const values[3]={impulse.x,impulse.y,impulse.z};
    if(!state->ragdoll_api->impulse(state->world,actor,values))
        throw state->module.error("Cannot apply ragdoll impulse");
    return true;
}

bool PhysicsScene::set_body_material(
    std::size_t index,float friction,float restitution) {
    if(!std::isfinite(friction)||!std::isfinite(restitution)||
       friction<0.f||friction>1.f||restitution<0.f||restitution>1.f||
       index>=state->snapshot.objects.size() ||
       state->snapshot.objects[index].mass<=0.f ||
       (index>=state->authored_count && !runtime_alive(index)))
        throw std::invalid_argument("Invalid physics body material");
    if(!state->body_material_api)return false;
    if(!state->body_material_api->configure(state->world,
        static_cast<std::uint32_t>(index),friction,restitution))
        throw state->module.error("Cannot configure dynamic body material");
    return true;
}
std::size_t PhysicsScene::authored_object_count() const { return state->authored_count; }
Scene const& PhysicsScene::authored_scene() const { return state->authored_snapshot; }
bool PhysicsScene::runtime_alive(std::size_t index) const
{
    return index >= state->authored_count &&
        index - state->authored_count < state->runtime_alive.size() &&
        state->runtime_alive[index - state->authored_count] != 0;
}

#include "physics_runtime_entities.inc"

std::size_t PhysicsScene::ecs_resident_entity_count() const
{
    return state->ecs.size();
}

#include "physics_scene_residency.inc"

void PhysicsScene::jump()
{
    if (!state->api.jump || !state->api.jump(state->world))
        throw state->module.error("Cannot jump physics player");
}

void PhysicsScene::set_world_wind(SkyWindFrame wind) {
    state->world_wind=std::move(wind);
    state->wind_enabled=true;
}

void PhysicsScene::set_wind_body_response(
    std::size_t index,SkyWindBodyResponse response) {
    if(index>=state->snapshot.objects.size() ||
       !valid_wind_body_response(response))
        throw std::invalid_argument("Invalid wind body response or entity index");
    state->wind_responses[index]=response;
}

void PhysicsScene::apply_impulse(std::size_t index, Vector3 impulse)
{
    auto const& objects=state->snapshot.objects;
    if (index>=objects.size() || objects[index].mass<=0.f || scene_pawn::is_pawn(state->snapshot,objects[index]) ||
        (index>=state->authored_count && !runtime_alive(index)) ||
        !std::isfinite(impulse.x) || !std::isfinite(impulse.y) ||
        !std::isfinite(impulse.z) ||
        std::hypot(impulse.x,impulse.y,impulse.z)>100.f)
        throw std::invalid_argument("Invalid physics impulse or dynamic body index");
    if(!state->api.apply_impulse ||
        !state->api.apply_impulse(state->world,static_cast<uint32_t>(index),
                                  impulse.x,impulse.y,impulse.z))
        throw state->module.error("Cannot apply physics impulse");
}

void PhysicsScene::move_static(std::size_t index, Vector3 position)
{
    if (index >= state->snapshot.objects.size() ||
        (index>=state->authored_count && !runtime_alive(index)) ||
        state->snapshot.objects[index].mass != 0.f ||
        !std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(position.z))
        throw std::runtime_error("Invalid static physics relocation");
    if (!state->api.move_static || !state->api.move_static(
            state->world, static_cast<uint32_t>(index), position.x, position.y, position.z))
        throw state->module.error("Cannot move static physics object");
    state->snapshot.objects[index].position = position;
}

std::optional<PhysicsCastHit> PhysicsScene::sweep_sphere(
    Vector3 start, Vector3 end, float radius, std::size_t ignore_index) const
{
    auto finite=[](Vector3 const& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!finite(start) || !finite(end) || !std::isfinite(radius) ||
        radius<=0.f || radius>2.f)
        throw std::invalid_argument("Invalid physics sphere cast");
    if (ignore_index!=static_cast<std::size_t>(-1) &&
        (ignore_index >= state->snapshot.objects.size() ||
         (ignore_index>=state->authored_count && !runtime_alive(ignore_index))))
        throw std::out_of_range("Invalid ignored physics body index");
    std::uint32_t const ignored=ignore_index==static_cast<std::size_t>(-1)
        ? UINT32_MAX : static_cast<std::uint32_t>(ignore_index);
    NorthStarPhysicsCastHit hit{};
    NorthStarPhysicsSurfaceHit surface_hit{};
    surface_hit.triangle_index=UINT32_MAX;
    if (state->surface_api) {
        if(!state->surface_api->sweep_sphere_surface(
            state->world,start.x,start.y,start.z,
            end.x,end.y,end.z,radius,ignored,&surface_hit))
            throw state->module.error("Physics surface sweep failed");
        hit=surface_hit.cast;
    } else if (!state->api.sweep_sphere ||
        !state->api.sweep_sphere(state->world,start.x,start.y,start.z,
            end.x,end.y,end.z,radius,ignored,&hit))
        throw state->module.error("Physics sphere sweep failed");
    if (!hit.hit) return std::nullopt;
    if (!std::isfinite(hit.fraction) || hit.fraction<0.f ||
        hit.fraction>1.f || !std::isfinite(hit.normal_x) ||
        !std::isfinite(hit.normal_y) || !std::isfinite(hit.normal_z) ||
        surface_hit.material_id>physics_surface::maximum)
        throw std::runtime_error("Physics provider returned invalid sweep hit");
    return PhysicsCastHit{hit.fraction,
        {hit.normal_x,hit.normal_y,hit.normal_z},hit.object_index,
        surface_hit.material_id,surface_hit.triangle_index};
}

void PhysicsScene::add_static_mesh(std::vector<Vector3> const& vertices,
                                  std::vector<std::uint32_t> const& triangles) {
    add_static_mesh(vertices,triangles,{});
}
#include "physics_channel_queries.inc"
void PhysicsScene::commit_streamed_terrain() {
    if(!state->terrain_api)
        throw std::runtime_error("Physics provider lacks streamed terrain extension");
    if(!state->terrain_api->commit(state->world))
        throw state->module.error("Physics provider terrain commit failed");
}
bool PhysicsScene::supports_streamed_terrain() const noexcept {
    return state->terrain_api!=nullptr;
}
std::uint32_t PhysicsScene::terrain_resident_count() const noexcept {
    return state->terrain_api ? state->terrain_api->resident_count(state->world) : 0u;
}
void PhysicsScene::upsert_terrain_chunk(std::int32_t cx,std::int32_t cz,
    std::vector<Vector3> const& vertices,
    std::vector<std::uint32_t> const& indices,
    std::vector<std::uint32_t> const& material_ids) {
    if(!state->terrain_api)
        throw std::runtime_error("Physics provider lacks streamed terrain extension");
    if(vertices.size()<4||vertices.size()>16384||indices.size()<6||
       indices.size()>98304||indices.size()%3)
        throw std::invalid_argument("Invalid streamed terrain mesh size");
    std::vector<float> xyz;
    xyz.reserve(vertices.size()*3);
    for(auto const& v:vertices){
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))
            throw std::invalid_argument("Invalid terrain vertex");
        xyz.insert(xyz.end(),{v.x,v.y,v.z});
    }
    for(auto const idx:indices)
        if(idx>=vertices.size())
            throw std::invalid_argument("Invalid terrain triangle index");
    if(!material_ids.empty() && material_ids.size()!=indices.size()/3)
        throw std::invalid_argument("Terrain material count must match triangles");
    const auto nv=std::uint32_t(vertices.size()),ni=std::uint32_t(indices.size());
    const bool ok=state->terrain_surface_api && !material_ids.empty()
        ? state->terrain_surface_api->upsert(state->world,cx,cz,xyz.data(),nv,
            indices.data(),ni,material_ids.data(),std::uint32_t(material_ids.size()))
        : state->terrain_api->upsert(state->world,cx,cz,xyz.data(),nv,indices.data(),ni);
    if(!ok)throw state->module.error("Physics provider terrain registration failed");
}
void PhysicsScene::remove_terrain_chunk(std::int32_t cx,std::int32_t cz) {
    if(!state->terrain_api)
        throw std::runtime_error("Physics provider lacks streamed terrain extension");
    if(!state->terrain_api->remove(state->world,cx,cz))
        throw state->module.error("Physics provider terrain eviction failed");
}

bool PhysicsScene::supports_surface_materials() const {
    return state->surface_api!=nullptr;
}
void PhysicsScene::add_static_mesh(std::vector<Vector3> const& vertices,
                                  std::vector<std::uint32_t> const& triangles,
                                  std::vector<std::uint32_t> const& material_ids)
{
    if (vertices.size()<3 || vertices.size()>1000000 ||
        triangles.size()<3 || triangles.size()>3000000 ||
        triangles.size()%3!=0)
        throw std::invalid_argument("Invalid static triangle mesh size");
    std::vector<float> flat;
    flat.reserve(vertices.size()*3);
    for (auto const& v : vertices) {
        if (!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))
            throw std::invalid_argument("Static mesh contains non-finite vertex");
        flat.insert(flat.end(),{v.x,v.y,v.z});
    }
    for(auto const index:triangles)
        if(index>=vertices.size())
            throw std::invalid_argument("Static mesh index out of range");
    if(!material_ids.empty()) {
        if(material_ids.size()!=triangles.size()/3 || !state->surface_api)
            throw std::invalid_argument("Triangle materials require the physics surface ABI");
        for(auto id:material_ids)
            if(id>physics_surface::maximum)
                throw std::invalid_argument("Unknown physics material ID");
        if(!state->surface_api->add_static_mesh_materials(state->world,
            flat.data(),static_cast<std::uint32_t>(vertices.size()),
            triangles.data(),static_cast<std::uint32_t>(triangles.size()),
            material_ids.data(),static_cast<std::uint32_t>(material_ids.size())))
            throw state->module.error("Physics material mesh registration failed");
        return;
    }
    if (!state->api.add_static_mesh ||
        !state->api.add_static_mesh(state->world,flat.data(),
            static_cast<std::uint32_t>(vertices.size()),triangles.data(),
            static_cast<std::uint32_t>(triangles.size())))
        throw state->module.error("Physics static triangle registration failed");
}

#include "physics_player_possession.inc"
#include "physics_player_root_motion.inc"
#include "physics_ai_motor_bridge.inc"

void PhysicsScene::enqueue_foot_plant(FootPlantEvent const& e) const {
    if(e.actor==std::size_t(-1)||!e.position.valid()||!e.normal.valid()||
       !e.forward.valid())return;
    std::lock_guard lock(state->ground_probe_mutex);
    if(state->foot_plant_events.size()>=64)state->foot_plant_events.pop_front();
    state->foot_plant_events.push_back(e);
}
std::vector<FootPlantEvent> PhysicsScene::drain_foot_plants() {
    std::lock_guard lock(state->ground_probe_mutex);
    std::vector<FootPlantEvent> out(state->foot_plant_events.begin(),
                                    state->foot_plant_events.end());
    state->foot_plant_events.clear();return out;
}
std::uint64_t PhysicsScene::enqueue_ground_probe(Vector3 start,Vector3 end,
    std::uint32_t channel,std::size_t ignore_index) const {
    auto finite=[](Vector3 const& p) {
        return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
            std::abs(p.x)<1000000.f&&std::abs(p.y)<1000000.f&&
            std::abs(p.z)<1000000.f;
    };
    if(!finite(start)||!finite(end)||start.y<=end.y ||
       start.y-end.y>5.f||channel>=16 ||
       (ignore_index!=std::size_t(-1) &&
        ignore_index>UINT32_MAX))
        return 0;
    std::lock_guard lock(state->ground_probe_mutex);
    if(state->ground_probe_pending.size()>=96)return 0;
    auto ticket=state->next_probe_ticket++;
    if(ticket==0)ticket=state->next_probe_ticket++;
    state->ground_probe_pending.push_back(
        {ticket,start,end,channel,ignore_index});
    return ticket;
}

std::optional<PhysicsGroundProbe> PhysicsScene::consume_ground_probe(
    std::uint64_t ticket) const {
    if(ticket==0)return std::nullopt;
    std::lock_guard lock(state->ground_probe_mutex);
    auto& results=state->ground_probe_completed;
    auto it=std::find_if(results.begin(),results.end(),
        [ticket](auto const& result){return result.first==ticket;});
    if(it==results.end())return std::nullopt;
    auto output=it->second;
    results.erase(it);
    return output;
}

core::SimulationStepReceipt PhysicsScene::step_tracked(
    float seconds,float input_x,float input_z) {
    const auto before=completed_fixed_ticks();
    step(seconds,input_x,input_z);
    const auto result=core::make_simulation_step_receipt(
        before,completed_fixed_ticks(),fixed_step_seconds());
    if(!result)throw std::runtime_error("Invalid native physics fixed-tick receipt");
    return *result;
}
std::uint64_t PhysicsScene::completed_fixed_ticks() const noexcept {
    return state->clock_api?state->clock_api->completed_ticks(state->world):0;
}
double PhysicsScene::fixed_step_seconds() const noexcept {
    return state->clock_api?state->clock_api->fixed_step_seconds(state->world):0.;
}
Vector3 PhysicsScene::player_support_velocity() const noexcept {
    auto const* api=state->support_motion_api;
    if(!api || !state->world)return {};
    float x=0.f,z=0.f;
    if(!api->support_velocity(state->world,&x,&z) ||
       !std::isfinite(x) || !std::isfinite(z))return {};
    return {x,0.f,z};
}
bool PhysicsScene::supports_world_rebase() const noexcept {
    return state->rebase_api!=nullptr;
}
math::RebaseParticipant PhysicsScene::make_world_rebase_participant() {
    auto const* api=state->rebase_api;
    if(!api)throw std::runtime_error(
        "Physics provider has no transactional World Rebase extension");
    void* raw=api->capture(state->world);
    if(!raw)throw state->module.error("Cannot capture physics rebase snapshot");
    auto native=std::shared_ptr<void>(raw,
        [api](void* p) {api->release(p);});
    struct HostSnapshot {
        Scene scene;
        std::vector<NorthStarBodyPose> poses;
        std::deque<State::DeferredGroundProbe> pending;
        std::deque<std::pair<std::uint64_t,PhysicsGroundProbe>> completed;
        std::uint64_t fixed_tick=0;
        std::map<uint64_t,endorphin::FixedController> fixed_ragdolls;
    };
    auto saved=std::make_shared<HostSnapshot>();
    saved->scene=state->snapshot;
    saved->poses=state->poses;
    saved->fixed_tick=completed_fixed_ticks();
    saved->fixed_ragdolls=state->fixed_ragdolls;
    {
        std::lock_guard lock(state->ground_probe_mutex);
        saved->pending=state->ground_probe_pending;
        saved->completed=state->ground_probe_completed;
    }
    // The physics-owned Flecs world participates inside Physics; an external
    // game ECS world, if present, must register its own separate participant.
    auto ecs=core::make_ecs_rebase_participant(state->ecs);
    return {"Physics",
        [this,api,native,saved,ecs](math::RebasePlan const& plan) {
            if(!math::finite(plan.local_shift) ||
               completed_fixed_ticks()!=saved->fixed_tick ||
               state->snapshot.objects.size()!=saved->scene.objects.size() ||
               !ecs.prepare(plan))return false;
            for(std::size_t i=0;i<saved->scene.objects.size();++i) {
                auto const& a=saved->scene.objects[i];
                auto const& b=state->snapshot.objects[i];
                if(a.node.id!=b.node.id ||
                   a.position.x!=b.position.x ||
                   a.position.y!=b.position.y ||
                   a.position.z!=b.position.z)return false;
                for(double val:{
                    double(a.position.x)+plan.local_shift.x,
                    double(a.position.y)+plan.local_shift.y,
                    double(a.position.z)+plan.local_shift.z})
                    if(!std::isfinite(val)||std::abs(val)>1000000.)
                        return false;
            }
            return api->validate(state->world,native.get(),
                plan.local_shift.x,plan.local_shift.y,plan.local_shift.z)!=0;
        },
        [this,api,native,saved,ecs](math::RebasePlan const& plan) {
            const auto& delta=plan.local_shift;
            if(!api->apply(state->world,native.get(),
                           delta.x,delta.y,delta.z))return false;
            if(!ecs.apply(plan))return false;
            for(auto& [actor,c]:state->fixed_ragdolls){
                auto& step=c.step;
                math::float3 d{float(delta.x),float(delta.y),float(delta.z)};
                step.start+=d;step.goal+=d;step.entry_com+=d;
                for(unsigned i=0;i<3;++i){
                    const float v=i==0?d.x:i==1?d.y:d.z;
                    step.site.origin[i]+=v;step.plan.target[i]+=v;
                    for(auto& part:step.initial_pose)part.position[i]+=v;
                }
            }
            for(auto& object:state->snapshot.objects) {
                object.position.x=float(double(object.position.x)+delta.x);
                object.position.y=float(double(object.position.y)+delta.y);
                object.position.z=float(double(object.position.z)+delta.z);
            }
            for(auto& pose:state->poses) {
                pose.x=float(double(pose.x)+delta.x);
                pose.y=float(double(pose.y)+delta.y);
                pose.z=float(double(pose.z)+delta.z);
            }
            std::lock_guard lock(state->ground_probe_mutex);
            const auto shift=[&](Vector3& p) {
                p.x=float(double(p.x)+delta.x);
                p.y=float(double(p.y)+delta.y);
                p.z=float(double(p.z)+delta.z);
            };
            for(auto& probe:state->ground_probe_pending) {
                shift(probe.start);shift(probe.end);
            }
            for(auto& result:state->ground_probe_completed)
                shift(result.second.point);
            return true;
        },
        [this,api,native,saved,ecs](math::RebasePlan const& plan) {
            state->fixed_ragdolls=saved->fixed_ragdolls;
            state->snapshot=saved->scene;
            state->poses=saved->poses;
            ecs.rollback(plan);
            {
                std::lock_guard lock(state->ground_probe_mutex);
                state->ground_probe_pending=saved->pending;
                state->ground_probe_completed=saved->completed;
            }
            if(!api->restore(state->world,native.get()))
                throw std::runtime_error("Native physics rebase restore failed");
        }
    };
}
void PhysicsScene::step(float seconds, float input_x, float input_z)
{
    if (!std::isfinite(seconds) || seconds <= 0.f)
        return;
    auto const controlled=state->controller.controlled_index(state->snapshot);
    std::optional<Vector3> previous;
    if(controlled)previous=state->snapshot.objects[*controlled].position;
    Vector3 root_delta{0.f,0.f,0.f};
    float root_seconds=0.f;
    if(state->root_motion_api &&controlled &&*controlled<=UINT32_MAX) {
        std::lock_guard<std::mutex> lock(state->root_motion_mutex);
        root_delta=state->queued_root_motion;
        root_seconds=state->queued_root_seconds;
        state->queued_root_motion={0.f,0.f,0.f};
        state->queued_root_seconds=0.f;
    }
    if(root_seconds>0.f &&
       !state->root_motion_api->submit(state->world,
           static_cast<std::uint32_t>(*controlled),
           root_delta.x,root_delta.y,root_delta.z,root_seconds))
        throw state->module.error("Physics provider refused Root Motion");
    // Opt-in breakdown on real large scenes: Jolt vs pose readback vs Flecs.
    static const bool debug_cost=std::getenv(
        "NORTHSTARCPP_QA_PHYSICS_BREAKDOWN")!=nullptr;
    auto const p0=debug_cost?std::chrono::steady_clock::now():
        std::chrono::steady_clock::time_point{};
    // Wind impulse is evaluated before Jolt/Bullet, never during GPU submit.
    if(state->wind_enabled &&state->api.apply_impulse) {
        auto const& objects=state->snapshot.objects;
        if(state->previous_wind_positions.size()!=objects.size()) {
            state->previous_wind_positions.resize(objects.size());
            for(std::size_t i=0;i<objects.size();++i)
                state->previous_wind_positions[i]=objects[i].position;
            state->previous_wind_dt=0.f;
        }
        const float dt=std::min(seconds,.1f);
        for(std::size_t i=0;i<objects.size();++i) {
            auto const& object=objects[i];
            const auto prior=state->previous_wind_positions[i];
            state->previous_wind_positions[i]=object.position;
            if(object.mass<=0.f ||scene_pawn::is_pawn(state->snapshot,object) ||
               (i>=state->authored_count&&!runtime_alive(i)))continue;
            SkyWindVelocity velocity{};
            if(state->previous_wind_dt>1.e-5f) {
                const double k=1./state->previous_wind_dt;
                const double x=(object.position.x-prior.x)*k;
                const double y=(object.position.y-prior.y)*k;
                const double z=(object.position.z-prior.z)*k;
                if(std::hypot(std::hypot(x,y),z)<120.)velocity={x,y,z};
            }
            SkyWindBodyResponse profile{};
            const auto it=state->wind_responses.find(i);
            if(it!=state->wind_responses.end())profile=it->second;
            else profile.projected_area_m2=double(object.size)*object.size;
            auto const sample=state->world_wind.at(
                object.position.x,object.position.y,object.position.z);
            const auto impulse=wind_body_impulse(sample,velocity,
                object.mass,dt,profile);
            if(std::hypot(std::hypot(impulse.x,impulse.y),impulse.z)>1.e-6)
                (void)state->api.apply_impulse(state->world,
                    static_cast<std::uint32_t>(i),
                    static_cast<float>(impulse.x),
                    static_cast<float>(impulse.y),
                    static_cast<float>(impulse.z));
        }
        state->previous_wind_dt=dt;
    }
    const bool fixed_control=!state->fixed_ragdolls.empty();
    if(fixed_control&&!set_fixed_callback([](void* context,float dt){
        auto& self=*static_cast<PhysicsScene*>(context);
        for(auto& [actor,c]:self.state->fixed_ragdolls){
            if(c.done)continue;
            auto phase=c.step.phase;
            auto old_servo=c.servo;auto support=c.has_support;
            bool ok=false;
            try{ok=c.tick(self,actor,dt);}catch(...){ok=false;}
            if(old_servo!=c.servo)
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin.step] fixed_tick=%llu load_servo=%u\n",
                    static_cast<unsigned long long>(c.ticks),unsigned(c.servo));
            if(phase!=c.step.phase)
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin.step] fixed_tick=%llu phase=%u lift=%.3f impulse=%.4f stable=%.3f\n",
                    static_cast<unsigned long long>(c.ticks),unsigned(c.step.phase),c.step.peak_lift,c.step.landing_impulse,c.step.stable_time);
            if(!support&&c.has_support)
                northstarcpp::diagnostics::console::logf("[INFO] [engine.endorphin.balance] fixed support tick=%llu\n",
                    static_cast<unsigned long long>(c.ticks));
            if(!ok){
                try{c.stop(self,actor);}catch(...){c.done=true;}
                if(c.integrity_abort)northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.endorphin.integrity] physical constraint error; powered step stopped at tick=%llu\n",
                    static_cast<unsigned long long>(c.ticks));
                if(c.audit_available)northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin.joint_audit] ticks=%llu max_anchor_m=%.6f max_limit_rad=%.6f max_target_rad=%.6f anchor_part=%u limit_part=%u\n",
                    static_cast<unsigned long long>(c.ticks),c.max_anchor_error,c.max_limit_error,c.max_target_error,
                    c.worst_anchor_part,c.worst_limit_part);
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin] phase=passive_muscles fixed_ticks=%llu elapsed=%.3f\n",
                    static_cast<unsigned long long>(c.ticks),c.elapsed);
            }
        }
    },this))throw std::runtime_error("Cannot install fixed ragdoll controller");
    struct FixedReset {
        PhysicsScene const& scene;bool active;
        ~FixedReset(){if(active)(void)scene.set_fixed_callback(nullptr,nullptr);}
    } reset{*this,fixed_control};
    const bool step_ok=state->api.step(state->world, seconds, input_x, input_z)!=0;
    if(fixed_control){
        (void)set_fixed_callback(nullptr,nullptr);reset.active=false;
    }
    if(!step_ok)throw state->module.error("Cannot update physics world");
    auto const p1=debug_cost?std::chrono::steady_clock::now():p0;
    state->read_poses();
    // Dispatch Jolt pre-solve impact estimates once per completed frame,
    // retaining a bounded copy for existing gameplay telemetry consumers.
    if(state->impacts_api) {
        std::array<NorthStarPhysicsImpactEvent,128> events{};
        auto const n=state->impacts_api->drain(state->world,events.data(),
            static_cast<std::uint32_t>(events.size()));
        if(n>events.size())throw state->module.error("Impact event overflow");
        auto const actor=state->controller.controlled_entity();
        for(std::uint32_t i=0;i<n;++i) {
            auto const& impact=events[i];
            if(state->preserved_impact_events.size()>=1024)
                state->preserved_impact_events.pop_front();
            state->preserved_impact_events.push_back(impact);
            if(actor &&controlled &&*controlled<=UINT32_MAX &&
               state->ragdoll_api &&state->ragdoll_motor_api &&
               !ragdoll_motor_suspended(actor) &&!ragdoll_requested(actor) &&
               endorphin::severe_player_impact(impact,
                   static_cast<std::uint32_t>(*controlled)) &&
               request_ragdoll(actor))
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin] actor=%llu"
                    " phase=auto_ragdoll impact_j=%.1f speed_mps=%.2f\n",
                    static_cast<unsigned long long>(actor),
                    impact.estimated_energy_j,
                    impact.normal_approach_speed_mps);
        }
    }
    auto const p2=debug_cost?std::chrono::steady_clock::now():p1;
    if(controlled && previous && state->player_animator) {
        auto const& position=state->snapshot.objects[*controlled].position;
        float const dx=position.x-previous->x,dz=position.z-previous->z;
        float const speed=std::sqrt(dx*dx+dz*dz)/seconds;
        float const rise=(position.y-previous->y)/seconds;
        bool grounded=std::abs(position.y)<.13f;
        auto hit=sweep_sphere({position.x,position.y+.22f,position.z},
                              {position.x,position.y-.35f,position.z},
                              .10f,*controlled);
        grounded |= hit && hit->normal.y>=.55f;
        state->player_animator->advance(std::min(seconds,.25f),speed,
                                        grounded,rise>.25f);
    }
    // Sync the simulation-local poses. The authored document remains immutable,
    // and replaying authored positions here would undo the ECS side of rebasing.
    auto const p3=debug_cost?std::chrono::steady_clock::now():p2;
    state->ecs.sync_positions(state->snapshot,state->authored_count);
    auto const p4=debug_cost?std::chrono::steady_clock::now():p3;
    state->ecs.step(std::min(seconds, 0.1f), 0.f, 0.f);
    if(debug_cost) {
        static std::uint64_t frames=0;
        if((++frames<=3 || frames%30==0)) {
            auto const p5=std::chrono::steady_clock::now();
            const auto ms=[](auto a,auto b) {
                return std::chrono::duration<double,std::milli>(b-a).count();
            };
            std::fprintf(stderr,
                "[QA] [physics.breakdown] frame=%llu bodies=%zu dt=%.4f native_ms=%.3f"
                " read_poses_ms=%.3f animator_ms=%.3f ecs_sync_ms=%.3f"
                " ecs_progress_ms=%.3f\n",
                static_cast<unsigned long long>(frames),
                state->snapshot.objects.size(),seconds,
                ms(p0,p1),ms(p1,p2),ms(p2,p3),ms(p3,p4),ms(p4,p5));
        }
    }

    // Queue from animation; execute only after the Jolt/Bullet simulation
    // step. Worker threads never access a mutable provider world.
    std::deque<State::DeferredGroundProbe> jobs;
    {
        std::lock_guard lock(state->ground_probe_mutex);
        jobs.swap(state->ground_probe_pending);
    }
    std::deque<std::pair<std::uint64_t,PhysicsGroundProbe>> completed;
    for(auto const& job:jobs) {
        PhysicsGroundProbe output;
        try {
            auto const hit=state->channels_api?
                raycast_channel(job.start,job.end,job.channel,false,job.ignore):
                sweep_sphere(job.start,job.end,.025f,job.ignore);
            if(hit && hit->normal.y>=.20f && hit->response==2u) {
                output.hit=true;
                output.normal=hit->normal;
                output.fraction=hit->fraction;
                output.object_index=hit->object_index;
                output.point=job.start+(job.end-job.start)*hit->fraction;
                if(!state->channels_api)
                    output.point-=output.normal*.025f;
            }
        } catch(std::exception const&) {
            if(!state->warned_ground_probe_provider) {
                state->warned_ground_probe_provider=true;
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.ik] Ground probe failed: ignoring unavailable contact\n");
            }
        }
        completed.emplace_back(job.ticket,output);
    }
    {
        std::lock_guard lock(state->ground_probe_mutex);
        for(auto& item:completed) {
            if(state->ground_probe_completed.size()>=192)
                state->ground_probe_completed.pop_front();
            state->ground_probe_completed.push_back(std::move(item));
        }
    }
}

#include "physics_vehicle_bindings.inc"

} // namespace northstarcpp
