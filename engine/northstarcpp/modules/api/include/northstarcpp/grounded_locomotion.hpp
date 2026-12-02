#pragma once
// Bounded, actor-owned terrain adaptation. Probes are executed by PhysicsScene
// after a simulation step; the animation frame only queues and consumes them.
#include <northstarcpp/procedural_ik.hpp>
#include <northstarcpp/physics.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace northstarcpp {
struct GroundedFootDefinition {
    std::string chain,ankle,toe_bone;
    math::float3 heel_offset{0.f,-.04f,-.11f};
    math::float3 toe_offset{0.f,-.04f,.16f};
    float clearance=.015f,max_raise=.20f,max_drop=.25f;
};
struct GroundedBodyDefinition {
    std::string pelvis,torso;
    float max_pelvis_drop=.12f,max_torso_tilt=.10f;
};
struct GroundedFootContact {
    std::optional<PhysicsGroundProbe> heel,toe;
};
struct GroundedFootReport {
    std::string_view chain;
    bool planted=false,heel_hit=false,toe_hit=false;
    bool authored_stance=false; // expected stance from clip, not Jolt support
    float heel_slip_meters=0.f,toe_slip_meters=0.f;
    float heel_gap_meters=0.f,toe_gap_meters=0.f;
    bool unreachable_release=false;
    float target_adjustment=0.f;
    // Unsolved error is a solver demand, NOT the observed residual foot slip.
    float pre_ik_anchor_error_meters=0.f,anchor_slip_meters=0.f;
    math::float3 anchor_world{};
    std::uint32_t support_body=UINT32_MAX;
};
class GroundedLocomotionController {
public:
    GroundedLocomotionController(Skeleton const&,
        std::vector<GroundedFootDefinition>,GroundedBodyDefinition);
    void reset() noexcept;
    bool provide_contact(std::string_view chain,GroundedFootContact contact);
    bool set_foot_phase(std::string_view chain,bool planting) noexcept;
    // Drop stale authored phases when a new clip takes control.
    void clear_foot_phases() noexcept;
    // Graph-driven swing-foot stride correction. Planted feet remain fixed.
    void set_stride_warp(float local_x,float local_z,float scale) noexcept;
    void finish_toes(SkeletonPose& pose,
        math::float4x4 const* rig_to_world=nullptr);
    // Call only after the final limb IK evaluation, on the same pose/frame.
    void measure_anchor_slip(SkeletonPose const&,math::float4x4 const& rig_to_world);
    void update(PhysicsScene const* physics,std::size_t ignored_body,
        SkeletonPose& pose,ProceduralIkController& ik,
        math::float4x4 const& rig_to_world,float dt,
        std::uint32_t query_channel=2);
    std::vector<GroundedFootReport> const& reports() const noexcept {
        return reports_;
    }
    float pelvis_offset() const noexcept {return pelvis_offset_;}
    std::size_t foot_count() const noexcept {return feet_.size();}
private:
    struct Foot {
        GroundedFootDefinition def;
        std::size_t ankle=0,toe=0;
        std::uint64_t heel_ticket=0,toe_ticket=0;
        GroundedFootContact contacts;
        math::float3 last_world{},locked_world{},locked_platform_local{};
        math::float3 locked_heel_world{},locked_toe_world{};
        math::float3 locked_heel_platform_local{},locked_toe_platform_local{};
        math::float4x4 locked_ankle_world_matrix{},locked_ankle_platform_local_matrix{};
        std::uint32_t locked_platform=UINT32_MAX;
        float toe_pitch=0.f;
        bool previous_plant_known=false;
        math::float3 previous_plant{};
        bool phase_explicit=false,phase_planted=false;
    // A forced release cannot silently replant until a real lift event.
    bool awaiting_lift=false;
        bool has_last=false,planted=false,has_contact=false;
        float time_without_contact=0.f,plant_age=0.f,contact_age=0.f;
    };
    Skeleton const* rig_;
    GroundedBodyDefinition body_;
    std::size_t pelvis_=0,torso_=0;
    std::vector<Foot> feet_;
    std::vector<GroundedFootReport> reports_;
    float pelvis_offset_=0.f,torso_tilt_=0.f;
    float stride_x_=0.f,stride_z_=0.f,stride_scale_=1.f;
};
}
