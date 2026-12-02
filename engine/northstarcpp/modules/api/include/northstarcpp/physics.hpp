// NorthStarCpp
// Author: Kayla Verner
// Updated: 2026

#pragma once

#include <memory>
#include <optional>
#include <vector>
#include <string>
#include <cstdint>

#include <northstarcpp/scene.hpp>
#include <northstarcpp/core/world_origin.hpp>
#include <northstarcpp/core/world_rebase.hpp>
#include <northstarcpp/core/simulation_step_receipt.hpp>
#include <northstarcpp/physics_rebase_plugin.h>
#include <northstarcpp/gameplay_possession_state.hpp>
#include <northstarcpp/physics_vehicle_plugin.h>
#include <northstarcpp/physics_clock_plugin.h>
#include <northstarcpp/physics_support_motion_plugin.h>
#include <northstarcpp/physics_vehicle_occupants_plugin.h>
#include <northstarcpp/physics_contact_impacts_plugin.h>
#include <northstarcpp/physics_ragdoll_plugin.h>
#include <northstarcpp/physics_ragdoll_motor_plugin.h>
#include <northstarcpp/physics_vehicle_frame_plugin.h>
#include <northstarcpp/sky_wind_body_response.hpp>

namespace northstarcpp {

class SceneWorld;
namespace endorphin { struct RigProfile; }
struct PhysicsCastHit {
    float fraction=1.f;
    Vector3 normal{0.f,0.f,0.f};
    std::uint32_t object_index=UINT32_MAX;
    // Optional Jolt surface extension; unknown if physics provider lacks it.
    std::uint32_t material_id=0;
    std::uint32_t triangle_index=UINT32_MAX;
    std::uint32_t response=2; // Block=2, Overlap=1
};

// Deferred simulation-tick ground probes. Caller enqueues at animation time,
// PhysicsScene executes up to 96 rays after a physics step, and the next
// animation frame consumes an immutable result. No concurrent Jolt access.
struct PhysicsGroundProbe {
    bool hit=false;
    Vector3 point{}, normal{0.f,1.f,0.f};
    std::uint32_t object_index=UINT32_MAX;
    float fraction=1.f;
};
// Produced only on a new physical IK foot plant, not a timer.
struct FootPlantEvent {
    std::size_t actor=std::size_t(-1);
    Vector3 position{},normal{0,1,0},forward{0,0,1};
    bool left=false;
};
struct PlayerAnimationFrame {
    std::uint64_t pawn_id=0;
    std::uint64_t mesh_id=0;
    std::string state;
    std::string clip;
    std::string previous_clip;
    float blend_alpha=1.f;
    float playback_seconds=0.f;
    bool grounded=true;
};
struct PhysicsContactEvent {
    std::uint32_t first_index=UINT32_MAX;
    std::uint32_t second_index=UINT32_MAX;
    std::uint32_t phase=0;    // 0 Begin, 1 End
    std::uint32_t response=2; // 1 Overlap, 2 Block
};

// Owns a simulation copy. Restarting play creates a new world from the authored scene.
class PhysicsScene {
public:
    explicit PhysicsScene(Scene const& source);
    ~PhysicsScene();

    PhysicsScene(PhysicsScene const&) = delete;
    PhysicsScene& operator=(PhysicsScene const&) = delete;

    Scene const& scene() const;
    std::string provider_name() const;
    std::string provider_version() const;
    northstarcpp::math::float4x4 orientation(std::size_t object_index) const;
    // Current collision-body transform in world space; used to attach a
    // planted foot anchor to a moving support object.
    std::optional<northstarcpp::math::float4x4> body_transform(
        std::size_t object_index) const;
    std::optional<math::WorldPosition> world_body_position(
        std::size_t object_index,math::WorldOriginSnapshot frame) const {
        auto body=body_transform(object_index);
        if(!body)return std::nullopt;
        const Vector3 position{body->elements[3][0],body->elements[3][1],body->elements[3][2]};
        return math::world_from_local(position,frame.position);
    }

    // Elapsed seconds and requested horizontal movement on X and Z in [-1, 1].
    void step(float seconds, float input_x = 0.f, float input_z = 0.f);
    // Actual fixed substeps completed by the selected provider, not estimates.
    std::uint64_t completed_fixed_ticks() const noexcept;
    // Runs the existing provider update and returns its ACTUAL 120 Hz steps.
    // A zero-step receipt is legitimate when accumulated time is insufficient.
    core::SimulationStepReceipt step_tracked(float seconds,
        float input_x=0.f,float input_z=0.f);
    double fixed_step_seconds() const noexcept;
    // Optional provider-owned moving base motion. Stationary ground, a
    // missing extension or airborne Pawn returns zero, not a fabricated value.
    Vector3 player_support_velocity() const noexcept;
    // Rebase participant captures authoritative native Jolt body positions.
    // Construct at a paused fixed-step barrier; never mutate origin from a worker.
    bool supports_world_rebase() const noexcept;
    math::RebaseParticipant make_world_rebase_participant();
    // Gameplay controls remain provider-neutral; both Bullet and Jolt support these.
    void jump();
    // Canonical PlayerController -> provider handoff; stable Scene V3 IDs.
    void possess(std::uint64_t entity_id);
    void unpossess();
    std::uint64_t controlled_entity() const noexcept;
    std::optional<std::size_t> controlled_index() const noexcept;
    // Explicit OnPossess/OnUnPossess stream, drained on the gameplay thread.
    std::optional<gameplay::PossessionEvent> poll_controller_event() noexcept;
    std::uint64_t dropped_controller_events() const noexcept;
    // Gameplay view is decoupled from physical possession: an authored camera
    // or spectator can be selected without transferring the controlled Pawn.
    void set_view_target(std::uint64_t entity_id);
    void reset_view_target() noexcept;
    std::uint64_t view_target() const noexcept;
    std::optional<std::size_t> view_target_index() const noexcept;
    // Optional provider-owned NPC motors; may be absent in Bullet/older Jolt.
    bool supports_ai_motor() const noexcept;
    void set_ai_move_intent(std::uint64_t pawn_id,float input_x,float input_z,float speed);
    void clear_ai_move_intent(std::uint64_t pawn_id);
    void set_sprinting(bool active);
    std::optional<PlayerAnimationFrame> player_animation() const;
    bool supports_root_motion() const noexcept;
    // Enqueue a bounded world-space displacement for the next physics tick.
    // Jolt applies it as motor velocity under collision response, never
    // by setting world position from the animation/render thread.
    bool enqueue_root_motion(std::uint64_t animated_entity,Vector3 delta_world,
        float seconds) const;
    void move_static(std::size_t index, Vector3 position);
    // Authored, non-colliding visual rotation does not change Pawn or rigidbody.
    void rotate_authored_visual(std::size_t index, Vector3 euler_degrees);
    // Provider-backed rigidbody rotation or visual-only runtime rotation.
    void rotate_runtime(std::size_t index, Vector3 euler_degrees);
    // Provider-neutral dynamic-body interaction (Bullet / Jolt).
    void apply_impulse(std::size_t index, Vector3 impulse);
    void set_world_wind(SkyWindFrame wind);
    void set_wind_body_response(std::size_t index,SkyWindBodyResponse response);
    // Transient script-owned entities use an append-only physics index.
    // The provider must support the optional runtime extension; existing
    // authored bodies retain their indices throughout Play mode.
    bool supports_runtime_entities() const;
    std::size_t spawn_runtime(SceneObject const& object);
    void destroy_runtime(std::size_t index);
    bool runtime_alive(std::size_t index) const;
    std::size_t authored_object_count() const;
    Scene const& authored_scene() const;
    // Reconcile streamed static collision bodies via optional provider API.
    // If the loaded provider lacks the extension, all original collisions
    // remain resident. Terrain and dynamic bodies are never evicted here.
    // Returns the number of changed static bodies.
    std::size_t sync_scene_residency(SceneWorld const& scene_world,
                                     Vector3 protected_position);
    bool supports_scene_residency() const;
    bool supports_collision_response_matrix() const;
    std::vector<PhysicsContactEvent> poll_collision_events(std::size_t max_events=1024);
    // Estimated pre-solve Jolt collision response; not actual solved impulse.
    std::vector<NorthStarPhysicsImpactEvent> poll_estimated_impacts(
        std::size_t max_events=256);
    // Optional Jolt constrained bodies; actor IDs are stable scene IDs.
    bool supports_ragdoll() const noexcept;
    bool supports_active_ragdoll() const noexcept;
    bool supports_ragdoll_geometry() const noexcept;
    bool set_ragdoll_step_servo(uint64_t actor,bool enabled) const;
    // Run a synchronous observer/controller inside native fixed substeps.
    // Callback must not recursively step, destroy or rebase the world.
    bool supports_fixed_callback() const noexcept;
    std::optional<std::vector<NorthStarRagdollJointAudit>> ragdoll_joint_audit(uint64_t actor) const;
    bool start_ragdoll_fixed_control(uint64_t actor,endorphin::RigProfile const& profile,
        std::vector<NorthStarRagdollMotorTarget> const& reference,bool experimental) const;
    bool ragdoll_fixed_control_active(uint64_t actor) const noexcept;
    void stop_ragdoll_fixed_control(uint64_t actor) const;
    bool set_fixed_callback(NorthStarPhysicsFixedCallback callback,void* context) const;
    std::optional<NorthStarRagdollStepSite> ragdoll_step_site(
        uint64_t actor,uint32_t terminal,Vector3 ground) const;
    std::optional<std::vector<NorthStarRagdollContact>>
        ragdoll_contacts(std::uint64_t actor) const;
    bool create_ragdoll_geometry(std::uint64_t actor,
        std::vector<NorthStarRagdollPart> const& parts,
        std::vector<NorthStarRagdollGeometry> const& geometry) const;
    std::optional<std::vector<NorthStarRagdollMassState>>
        observe_ragdoll_mass(std::uint64_t actor) const;
    bool configure_ragdoll_muscles(std::uint64_t actor,
        std::vector<NorthStarRagdollMuscle> const& muscles) const;
    bool drive_ragdoll_muscles(std::uint64_t actor,
        std::vector<NorthStarRagdollMotorTarget> const& targets) const;
    bool disable_ragdoll_muscles(std::uint64_t actor) const;
    bool supports_ragdoll_motor() const noexcept;
    bool request_ragdoll(std::uint64_t actor);
    bool ragdoll_requested(std::uint64_t actor) const noexcept;
    bool request_ragdoll_getup(std::uint64_t actor);
    bool ragdoll_getup_requested(std::uint64_t actor) const noexcept;
    void clear_ragdoll_request(std::uint64_t actor) const noexcept;
    // Frame-boundary provider handoff; never call concurrently with physics.step.
    bool suspend_ragdoll_motor(std::uint64_t actor,std::size_t index) const;
    bool restore_ragdoll_motor(std::uint64_t actor,std::size_t index,
        Vector3 feet_world) const;
    bool ragdoll_motor_suspended(std::uint64_t actor) const noexcept;
    bool set_ragdoll_recovery(std::uint64_t actor,bool enabled) const;
    std::optional<NorthStarRagdollRecoveryProbe> probe_ragdoll_recovery(
        uint64_t actor,std::vector<NorthStarRagdollPartPose> const& parts) const;
    bool submit_ragdoll_recovery_pose(std::uint64_t actor,
        std::vector<NorthStarRagdollPartPose> const& parts) const;
    std::optional<Vector3> plan_ragdoll_getup(
        std::uint64_t actor,std::size_t pawn_index,
        Vector3 pelvis_world) const;
    bool create_ragdoll(std::uint64_t actor,
        std::vector<NorthStarRagdollPart> const& parts) const;
    bool destroy_ragdoll(std::uint64_t actor) const;
    bool set_ragdoll_camera_part(std::uint64_t actor,std::uint32_t part) const;
    std::optional<Vector3> ragdoll_camera_position(std::uint64_t actor) const;
    std::size_t ragdoll_part_count(std::uint64_t actor) const noexcept;
    std::optional<std::vector<NorthStarRagdollPartPose>> ragdoll_pose(
        std::uint64_t actor,std::size_t parts) const;
    // One total impulse (N*s), distributed by body mass.
    bool ragdoll_impulse(std::uint64_t actor,Vector3 impulse);
    // Optional localized impulse on a single segment at a world hit point.
    bool ragdoll_impulse_at(std::uint64_t actor,std::uint32_t part,
        Vector3 impulse,Vector3 point);
    // Generic optional rigid-body surface material: shell and ball gameplay
    // are configured by asset/profile, not inferred from mass or size.
    bool set_body_material(std::size_t index,float friction,float restitution);
    std::size_t ecs_resident_entity_count() const;

    // Provider-neutral convex camera collision query and static triangle mesh
    // registration. Does not mutate Scene::objects or replace authoring assets.
    std::optional<PhysicsCastHit> sweep_sphere(Vector3 start, Vector3 end,
        float radius, std::size_t ignore_index=static_cast<std::size_t>(-1)) const;
    void add_static_mesh(std::vector<Vector3> const& vertices,
                         std::vector<std::uint32_t> const& triangle_indices);
    // Optional physics extension for replacing and evicting collision height
    // chunks without changing legacy Physics ABI 4 or authored scene indices.
    bool supports_streamed_terrain() const noexcept;
    void upsert_terrain_chunk(std::int32_t chunk_x,std::int32_t chunk_z,
                              std::vector<Vector3> const& vertices,
                              std::vector<std::uint32_t> const& triangle_indices,
                              std::vector<std::uint32_t> const& material_ids={});
    void remove_terrain_chunk(std::int32_t chunk_x,std::int32_t chunk_z);
    void commit_streamed_terrain();
    std::uint32_t terrain_resident_count() const noexcept;

    bool supports_channel_queries() const noexcept;
    // Queries use a 0..15 project collision channel and respect Block/Overlap/Ignore.
    std::optional<PhysicsCastHit> sweep_sphere_channel(
        Vector3 start,Vector3 end,float radius,std::uint32_t query_channel,
        bool include_overlaps=false,
        std::size_t ignore_index=static_cast<std::size_t>(-1)) const;
    std::optional<PhysicsCastHit> raycast_channel(
        Vector3 start,Vector3 end,std::uint32_t query_channel,
        bool include_overlaps=false,
        std::size_t ignore_index=static_cast<std::size_t>(-1)) const;

    // Bounded, one-physics-step-latency ground probe API. Only the physics
    // simulation thread executes provider queries. A zero ticket is invalid;
    // a ready result with hit=false represents a ray miss.
    void enqueue_foot_plant(FootPlantEvent const&) const;
    std::vector<FootPlantEvent> drain_foot_plants();
    std::uint64_t enqueue_ground_probe(Vector3 start,Vector3 end,
        std::uint32_t query_channel=2u,
        std::size_t ignore_index=static_cast<std::size_t>(-1)) const;
    std::optional<PhysicsGroundProbe> consume_ground_probe(
        std::uint64_t ticket) const;

    // Optional Jolt physics surface material extension.
    bool supports_surface_materials() const;
    void add_static_mesh(std::vector<Vector3> const& vertices,
                         std::vector<std::uint32_t> const& triangle_indices,
                         std::vector<std::uint32_t> const& material_ids);

    // Optional Jolt 6-DOF native vehicle dynamics.
    bool supports_native_vehicle() const;
    void create_native_vehicle(std::size_t index,NorthStarVehicleRig const& rig,float yaw);
    void destroy_native_vehicle(std::size_t index);
    void native_vehicle_controls(std::size_t index,float throttle,
                                 float steering,float brake,float handbrake=0.f);
    NorthStarPhysicsVehiclePose native_vehicle_pose(std::size_t index) const;
    bool supports_native_vehicle_interpolation() const noexcept;
    NorthStarPhysicsVehiclePose native_vehicle_render_pose(std::size_t index) const;
    NorthStarVehicleWheelState native_vehicle_wheel(std::size_t index,std::uint32_t wheel) const;
    std::uint32_t native_vehicle_wheel_count(std::size_t index) const;

    // Optional physics-owned passenger attachments. Physics controls the
    // passenger collider throughout the fixed tick; no render-thread chase.
    bool supports_vehicle_occupants() const noexcept;
    bool vehicle_occupant_attached(std::size_t pawn_index) const;
    void attach_vehicle_occupant(std::size_t vehicle_index,
        std::size_t pawn_index,Vector3 local_seat,float seat_yaw);
    // Requires validated world-space egress. Returns inherited point velocity.
    Vector3 exit_vehicle_occupant(std::size_t pawn_index,Vector3 world_exit);

private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace northstarcpp
