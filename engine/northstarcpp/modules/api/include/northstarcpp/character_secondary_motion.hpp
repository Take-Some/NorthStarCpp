// NorthStar Engine — native skinned cloth/hair secondary motion.
// Provider neutral; ECS and YCD skeleton remain the source of primary motion.
#pragma once
#include <northstarcpp/mesh_asset.hpp>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_set>

namespace northstarcpp {
struct CharacterSecondaryMotionConfig {
    bool cloth=true;
    bool hair=true;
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
    float max_offset=0.f;
    std::size_t body_contacts=0;
    std::size_t self_contacts=0;
};
// Derive anatomically placed collision capsules from the same current YCD
// palette as the skinned garment. No project-local collision primitives.
struct Skeleton;
std::vector<CharacterBodyCapsule> character_animated_body_capsules(
    Skeleton const& skeleton,
    std::vector<math::float4x4> const& mesh_skin_palette,
    math::float4x4 const& mesh_to_skeleton);
bool character_secondary_motion_candidate(MeshAsset const& mesh) noexcept;
class CharacterSecondaryMotion final {
public:
    void reset() noexcept;
    // Rebuild when the source skinned topology or appearance changes.
    void initialize(MeshAsset const& skinned,
                    CharacterSecondaryMotionConfig const& config={});
    // The caller supplies fresh YCD-skinned vertices on every frame; only
    // accessory hair/clothing changes, preserving skin normals/UV topology.
    void step(MeshAsset& skinned, float delta_seconds,
              Vector3 const& world_motion={0.f,0.f,0.f},
              std::vector<CharacterBodyCapsule> const& animated_body={});
    bool active() const noexcept {return !particles_.empty();}
    CharacterSecondaryMotionStats stats() const noexcept {return stats_;}
    void set_config(CharacterSecondaryMotionConfig const& config);
private:
    enum class Region:std::uint8_t {cloth,hair};
    struct Particle {
        std::uint32_t vertex=0;
        Region region=Region::cloth;
        Vector3 position{},previous{},skin{},rest{};
        float mobility=0.f;  // zero => skeleton-pinned
    };
    struct Edge {
        std::uint32_t a=0,b=0;
    };
    std::vector<Particle> particles_;
    std::vector<Edge> edges_;
    std::unordered_set<std::uint64_t> neighboring_vertices_;
    std::vector<std::int32_t> vertex_to_particle_;
    std::vector<Vector3> normal_accum_;
    CharacterSecondaryMotionConfig config_;
    CharacterSecondaryMotionStats stats_;
    float elapsed_=0.f;
    bool first_step_=true;
};
} // namespace northstarcpp
