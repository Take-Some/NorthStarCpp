#pragma once
// NorthStarCpp first-person pistol effects. Short-lived GPU proxies are
// separate from physically persistent brass bodies; gameplay owns the state.
// No dependency on CDPR assets or the renderer provider ABI.
#include <northstarcpp/scene.hpp>
#include <northstarcpp/vfx_budget.hpp>
#include <northstarcpp/vfx_decal_manager.hpp>
#include <northstarcpp/vfx_domain_systems.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <optional>
#include <utility>
namespace northstarcpp {
class PhysicsScene;
struct WeaponFxVisual {
    Vector3 position{};
    Vector3 scale{1.f,1.f,1.f};
    std::uint32_t rgb=0xffffff;
    // 0=flash, 1=spark, 2=smoke, 3=impact dust,
    // 4=ballistic tracer, 5=surface-aligned impact mark.
    std::uint8_t kind=0;
    float opacity=1.f;
    Vector3 motion{};
    float rotation=0.f;
};
// Surface classification is supplied by the collision/material owner.
// Never infer gameplay damage or physical materials from VFX.
// Unknown is an explicit fallback when the provider has no surface metadata.
enum class WeaponImpactSurface : std::uint8_t {
    unknown=0, metal=1, concrete=2, wood=3, soil=4, glass=5, organic=6
};
// Active only for the current Play world; casings have NO lifetime or
// distance-based despawn. The runtime's finite physics-body budget still
// applies, and overflow is reported rather than silently removing brass.
class FpsWeaponEffects {
public:
    // Particle motion is swept against the active PhysicsScene after the
    // simulation step. This is collision querying, not one Jolt rigid body
    // per visual particle.
    void advance(float dt,PhysicsScene const* physics=nullptr);
    // Emit only muzzle/ejection VFX. This must be used by gameplay when
    // the weapon/physics system already owns its cartridge casings.
    // It never creates or deletes a PhysicsScene body.
    bool emit_shot(Vector3 eye,Vector3 aim);
    // Precise world-space muzzle socket for scripted/custom weapons.
    bool emit_at(Vector3 muzzle,Vector3 aim);
    bool emit_impact(Vector3 position,Vector3 normal,
                     Vector3 incoming,WeaponImpactSurface surface);
    bool emit_tracer(Vector3 from,Vector3 to);
    // Compatibility for standalone FPS QA where no separate casing
    // subsystem exists. Do not use from an equipped weapon with shell FX.
    bool on_shot(PhysicsScene& physics,Vector3 eye,Vector3 aim);
    void reset();
    void configure_budget(VfxBudget policy);
    VfxBudget budget() const noexcept {return budget_;}
    VfxTelemetry telemetry() const noexcept {return telemetry_;}
    std::size_t casing_count() const noexcept {return casings_.size();}
    std::size_t rejected_casings() const noexcept {return rejected_casings_;}
    std::vector<std::size_t> const& casing_indices() const noexcept {return casings_;}
    std::vector<WeaponFxVisual> const& visuals() const noexcept {return visuals_;}
    // Exact provider-authoritative tracer ray, visible only in debug overlay.
    std::optional<std::pair<Vector3,Vector3>> debug_last_ray() const noexcept {
        return debug_ray_;
    }
    vfx::DecalManager const& decals() const noexcept {return decals_;}
    vfx::DecalManager& decals() noexcept {return decals_;}
    vfx::EngineVfxSystem& world_vfx() noexcept {return world_vfx_;}
    vfx::EngineVfxSystem const& world_vfx() const noexcept {return world_vfx_;}
    void set_vfx_listener(Vector3 position) noexcept {vfx_listener_=position;}
private:
    struct Particle {
        Vector3 origin{},velocity{};
        float start=0.f,life=1.f;
        float width=.01f,stretch=.01f,rotation=0.f;
        std::uint32_t seed=0;
        std::uint8_t kind=2;
    };
    struct Burst {
        Vector3 muzzle{},direction{},right{};
        float age=0.f;
        std::uint32_t seed=0;
        float expire_after=1.50f;
        bool muzzle_flash=true;
        std::vector<Particle> particles;
    };
    std::uint64_t sequence_=0;
    // Physical IDs must not be reused when VFX is reset mid-scene.
    std::uint64_t casing_sequence_=0;
    VfxBudget budget_{};
    vfx::DecalManager decals_{};
    vfx::EngineVfxSystem world_vfx_{};
    Vector3 vfx_listener_{};
    VfxTelemetry telemetry_{};
    std::size_t rejected_casings_=0;
    std::vector<std::size_t> casings_;
    std::vector<Burst> bursts_;
    std::vector<WeaponFxVisual> visuals_;
    std::optional<std::pair<Vector3,Vector3>> debug_ray_;
    float debug_ray_age_=0.f;
    void spawn_burst(Vector3 muzzle,Vector3 direction);
    Burst& begin_event(Vector3 position,Vector3 direction,
                       float duration,bool flash);
    void spawn_impact(Vector3 position,Vector3 normal,
                      Vector3 incoming,WeaponImpactSurface surface);
    void rebuild_visuals();
};
}
