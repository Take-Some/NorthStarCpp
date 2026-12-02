// NorthStar Engine — native skinned cloth/hair secondary motion.
// Provider neutral; ECS and YCD skeleton remain the source of primary motion.
#pragma once
#include <northstarcpp/mesh_asset.hpp>
#include <northstarcpp/render_deformation_api.h>
#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <vector>
#include <unordered_set>

namespace northstarcpp {
struct CharacterSecondaryMotionConfig {
    bool cloth=true;
    bool hair=true;
    // Authored opt-in: two-column ribbon cards have their root at minimum UV V.
    // Unsupported/ambiguous components retain the legacy attachment model.
    bool hair_card_roots=false;
    float gravity=6.f;          // m/s^2 in Y-up character/model space
    float damping=.94f;         // Verlet displacement retention at 60 Hz
    float stiffness=.70f;       // 0..1, structural edge correction
    float follow=.13f;          // Follow to the new animated skin position
    float wind=.32f;            // Wind acceleration in m/s^2
    float max_displacement=.18f; // Absolute pose envelope (anti-tunneling)
    unsigned iterations=3;
    bool body_collision=true;
    bool self_collision=true;
    float body_contact_margin=.006f;
    float self_collision_distance=.012f;
    std::size_t self_collision_budget=6000;
    bool orientation_guard=true;
    float min_projected_area_ratio=.20f;
    bool xpbd=false;             // experimental: compliant pose-relative distances
    float stretch_compliance=1.e-7f;
    float bend_compliance=2.e-5f;
    float max_relative_stretch_error=.35f; // final XPBD geometric safety bound
    float simulation_cell_size=0.f; // zero: full resolution; meters, experimental
    bool profile=false;
    bool colored_constraints=false;
    bool parallel_constraints=false; // one reusable worker, opt-in colored schedule
    bool bend_distances=false;    // opposite vertices, not a dihedral angle

};
struct CharacterBodyCapsule {
    Vector3 start{},end{}; // Posed, YDD-model-space capsule
    float radius=.1f;
};
struct CharacterSecondaryMotionStats {
    std::size_t vertices=0;
    std::size_t anchored=0;
    std::size_t edges=0;
    std::size_t cloth_vertices=0;
    std::size_t hair_vertices=0;
    std::size_t hair_cards=0,hair_root_vertices=0,hair_tip_vertices=0,hair_fallback_vertices=0;
    std::size_t hair_body_contacts=0;
    std::size_t hair_card_fallbacks=0,hair_reset_vertices=0;
    float hair_max_offset=0.f,hair_root_max_error=0.f;
    float hair_tip_max_offset=0.f,hair_tip_rms_offset=0.f;
    float hair_tip_max_relative_speed=0.f; // Change of skin-relative offset, m/s.
    float hair_max_capsule_penetration=0.f; // Beyond the authored-distance contact surface.
    float max_offset=0.f;
    std::size_t body_contacts=0;
    std::size_t self_contacts=0;
    std::size_t orientation_corrections=0;
    std::size_t orientation_fallbacks=0;
    std::size_t bending_edges=0;
    std::size_t xpbd_projections=0;
    std::size_t strain_guard_hits=0;
    float max_relative_edge_error=0.f;
    bool archetype_reused=false;
    std::size_t stretch_colors=0,bend_colors=0,parallel_batches=0;
    std::size_t simulation_vertices=0,simulation_edges=0,simulation_fallbacks=0,transfer_contact_rejections=0;
    double transfer_ms=0;
    double integrate_ms=0,project_ms=0,contact_ms=0,guard_ms=0,normals_ms=0;
    double self_contact_ms=0,body_contact_ms=0;

};
// Derive anatomically placed collision capsules from the same current YCD
// palette as the skinned garment. full_head adds an authored hair-profile skull
// proxy sized from the eye landmarks and attached rigidly to the Head palette.
struct Skeleton;
std::vector<CharacterBodyCapsule> character_animated_body_capsules(
    Skeleton const& skeleton,
    std::vector<math::float4x4> const& mesh_skin_palette,
    math::float4x4 const& mesh_to_skeleton,bool full_head=false);
bool character_secondary_motion_candidate(MeshAsset const& mesh) noexcept;
struct CharacterGpuClothTopology {
    std::vector<NorthStarDeformRange> groups,colors,adjacency;
    std::vector<uint32_t> members,vertex_group,faces;
    std::vector<NorthStarDeformEdge> edges;
    std::vector<NorthStarDeformTriangle> triangles;
    std::vector<float> mobility;
};
class CharacterSecondaryMotion final {
public:
    void reset() noexcept;
    // Rebuild when the source skinned topology or appearance changes.
    void initialize(MeshAsset const& skinned,
                    CharacterSecondaryMotionConfig const& config={});
    // The caller supplies fresh YCD-skinned vertices on every frame; only
    // accessory hair/clothing changes, preserving skin normals/UV topology.
    // model_motion is actor translation in CURRENT model axes. The optional
    // affine map transports old model coordinates into the current actor frame
    // (previous_model_to_world * inverse(current_model_to_world), row vectors).
    // Rooted cards retain inertial positions through both actor and head turns.
    void step(MeshAsset& skinned, float delta_seconds,
              Vector3 const& model_motion={0.f,0.f,0.f},
              std::vector<CharacterBodyCapsule> const& animated_body={},
              math::float4x4 const* previous_to_current_model=nullptr);
    CharacterGpuClothTopology gpu_cloth_topology() const;
    bool active() const noexcept {return !particles_.empty();}
    CharacterSecondaryMotionStats stats() const noexcept {return stats_;}
    void set_config(CharacterSecondaryMotionConfig const& config);
    bool shares_archetype(CharacterSecondaryMotion const& other) const noexcept {return archetype_&&archetype_==other.archetype_;}
private:
    enum class Region:std::uint8_t {cloth,hair};
    struct Particle {
        std::uint32_t vertex=0;
        Region region=Region::cloth;
        Vector3 position{},previous{},skin{},rest{};
        float mobility=0.f;  // zero => skeleton-pinned
        bool rooted_hair=false,hair_tip=false;
        std::uint32_t hair_card=UINT32_MAX;
        Vector3 reported_offset{};
    };
    struct Edge {
        std::uint32_t a=0,b=0;
    };
    struct Archetype {
        std::vector<Edge> edges,bending_edges;
        std::vector<std::array<std::uint32_t,3>> faces;
        std::unordered_set<std::uint64_t> neighbors;
        std::vector<std::vector<std::uint32_t>> stretch_colors,bend_colors;
        std::vector<std::uint32_t> source_indices;
        std::vector<std::int32_t> mapping;
        std::vector<std::array<std::size_t,2>> ranges;
        std::uint64_t signature=0;
    };
    std::shared_ptr<Archetype const> archetype_;
    // The reduced instance is private; it never recursively reduces.
    std::unique_ptr<CharacterSecondaryMotion> reduced_;
    MeshAsset reduced_mesh_;
    std::vector<std::uint32_t> cluster_,cluster_count_;
    std::vector<Vector3> reduced_skin_,transfer_offsets_,transfer_sum_;
    std::vector<unsigned> transfer_count_;
    bool reset_reduced_=false;
    void initialize_reduced(MeshAsset const&);

    std::vector<Particle> particles_;
    std::vector<float> stretch_lambda_,bend_lambda_,stretch_targets_,bend_targets_;
    std::vector<Vector3> face_reference_,contact_normals_;
    std::vector<float> face_area2_;
    std::vector<unsigned char> invalid_particles_;
    std::vector<std::int32_t> vertex_to_particle_;
    std::vector<Vector3> normal_accum_;
    CharacterSecondaryMotionConfig config_;
    CharacterSecondaryMotionStats stats_;
    float elapsed_=0.f,previous_dt_=0.f;
    bool first_step_=true;
};
} // namespace northstarcpp
