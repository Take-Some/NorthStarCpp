// NorthStar: evidence-gated world sound emitters.
// Audio is emitted by existing entities or witnessed physics events, NEVER
// selected randomly from a weather preset or by scene-object name alone.
#pragma once
#include <northstarcpp/audio_plugin.h>
#include <northstarcpp/physics_surface.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <vector>
namespace northstarcpp::acoustics {
using EntityId=std::uint64_t;
enum class AudioCause : std::uint8_t {
    FoliageMotion, RainSurfaceImpact, FootGroundContact,
    VehiclePowertrain, MechanicalMotion, BodyContact
};
enum class Surface : std::uint8_t {
    Unknown, Foliage, Soil, Grass, Stone, Concrete, Metal,
    Wood, Glass, Water, Fabric
};
inline Surface from_physics_material(std::uint32_t id) noexcept {
    switch(id) {
    case physics_surface::dirt:case physics_surface::mud:return Surface::Soil;
    case physics_surface::grass:return Surface::Grass;
    case physics_surface::metal:return Surface::Metal;
    case physics_surface::stone:return Surface::Stone;
    case physics_surface::water:return Surface::Water;
    case physics_surface::wood:return Surface::Wood;
    default:return Surface::Unknown;
    }
}
enum class Evidence : std::uint8_t {
    None, CanopyMeshMaterial, RainCollision, FootPhysicsContact,
    RunningPowertrain, ActiveMechanism, JoltBodyContact
};
// 0 is never a real Scene V3 entity. Event-only sounds (e.g. raindrops)
// must carry an event ID, witnessed physics position and surface.
struct AudioEmitterComponent {
    EntityId entity=0;
    std::uint64_t event=0;
    AudioCause cause=AudioCause::FoliageMotion;
    Evidence evidence=Evidence::None;
    Surface surface=Surface::Unknown;
    NorthStarAudioVector3 world_position{};
    float excitation=0.f;   // physical wind/impact/engine/load amplitude, [0,1]
    float radius_metres=42.f;
    bool looping=false;
    bool source_resident=false;  // source currently in simulated/streamed scene
};
struct EmitterKey {
    EntityId entity=0;
    AudioCause cause=AudioCause::FoliageMotion;
    std::uint64_t event=0;
    bool operator<(EmitterKey const& rhs) const noexcept {
        if(entity!=rhs.entity)return entity<rhs.entity;
        if(cause!=rhs.cause)return cause<rhs.cause;
        return event<rhs.event;
    }
};
inline bool finite(NorthStarAudioVector3 p) noexcept {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
inline bool valid(AudioEmitterComponent const& c) noexcept {
    if(!c.source_resident || !finite(c.world_position) ||
       !std::isfinite(c.excitation) || c.excitation<=0.f ||
       c.excitation>1.f || !std::isfinite(c.radius_metres) ||
       c.radius_metres<=0.f || c.radius_metres>2000.f)
        return false;
    switch(c.cause) {
    case AudioCause::FoliageMotion:
        return c.entity!=0 && c.evidence==Evidence::CanopyMeshMaterial &&
               c.surface==Surface::Foliage && c.looping;
    case AudioCause::RainSurfaceImpact:
        return c.event!=0 && c.evidence==Evidence::RainCollision &&
               c.surface!=Surface::Unknown && !c.looping;
    case AudioCause::FootGroundContact:
        return c.entity!=0 && c.event!=0 &&
               c.evidence==Evidence::FootPhysicsContact &&
               c.surface!=Surface::Unknown && !c.looping;
    case AudioCause::VehiclePowertrain:
        return c.entity!=0 && c.evidence==Evidence::RunningPowertrain &&
               c.looping;
    case AudioCause::MechanicalMotion:
        return c.entity!=0 && c.evidence==Evidence::ActiveMechanism;
    case AudioCause::BodyContact:
        return c.event!=0 && c.evidence==Evidence::JoltBodyContact &&
               c.surface!=Surface::Unknown && !c.looping;
    }
    return false;
}
inline EmitterKey key(AudioEmitterComponent const& c) noexcept {
    return {c.entity,c.cause,c.event};
}

// This registry does not generate synthetic events and owns no audio device.
// It validates witnessed events from Jolt/particles/vehicles and offers a
// frame-consistent catalog to providers and audio LOD/occlusion schedulers.
class AudioEmitterRegistry final {
public:
    bool upsert(AudioEmitterComponent const& component) {
        if(!valid(component))return false;
        active_.insert_or_assign(key(component),component);
        return true;
    }
    bool erase(EmitterKey const& k) {return active_.erase(k)!=0;}
    void erase_entity(EntityId entity) {
        for(auto it=active_.begin();it!=active_.end();) {
            if(it->second.entity==entity)it=active_.erase(it);
            else ++it;
        }
    }
    void reset() noexcept {active_.clear();}
    std::size_t size() const noexcept{return active_.size();}
    std::optional<AudioEmitterComponent> find(EmitterKey const& k) const {
        auto const it=active_.find(k);
        if(it==active_.end())return std::nullopt;
        return it->second;
    }
    void end_frame(std::vector<EntityId> const& resident_entities,
                   std::vector<std::uint64_t> const& witnessed_events) {
        // A streamed-out entity may not keep its looping voice.
        // One-shots survive until the consumer acknowledges the event.
        for(auto it=active_.begin();it!=active_.end();) {
            auto const& c=it->second;
            auto const is_resident=c.entity==0 ||
                std::find(resident_entities.begin(),resident_entities.end(),
                          c.entity)!=resident_entities.end();
            auto const witnessed=c.looping||(
                std::find(witnessed_events.begin(),witnessed_events.end(),
                          c.event)!=witnessed_events.end());
            if(!is_resident||!witnessed)it=active_.erase(it);
            else ++it;
        }
    }
    std::vector<AudioEmitterComponent> snapshot() const {
        std::vector<AudioEmitterComponent> out;
        out.reserve(active_.size());
        for(auto const& [id,c]:active_)out.push_back(c);
        return out;
    }
private:
    std::map<EmitterKey,AudioEmitterComponent> active_;
};

// Geometry-driven acoustic attenuation. Physics query must be read-only,
// invoked on the simulation thread, and identify actual material on hit.
struct AcousticHit {
    Surface surface=Surface::Unknown;
    float distance=0.f;
};
struct AcousticResult {
    float gain=1.f,high_frequency=1.f;
    float delay_seconds=0.f;
    float early_reflection=0.f; // wet/send amount for a future DSP bus
    unsigned obstacles=0;
};
inline float transmission(Surface material) noexcept {
    switch(material) {
    case Surface::Fabric:return .52f;
    case Surface::Foliage:return .64f;
    case Surface::Glass:return .35f;
    case Surface::Wood:return .28f;
    case Surface::Soil:return .30f;
    case Surface::Grass:return .47f;
    case Surface::Water:return .18f;
    case Surface::Stone:case Surface::Concrete:return .14f;
    case Surface::Metal:return .09f;
    default:return .22f;
    }
}
inline float reflective(Surface material) noexcept {
    switch(material) {
    case Surface::Metal:case Surface::Glass:return .75f;
    case Surface::Concrete:case Surface::Stone:return .62f;
    case Surface::Wood:return .40f;
    case Surface::Water:return .50f;
    case Surface::Fabric:case Surface::Foliage:return .12f;
    case Surface::Grass:case Surface::Soil:return .08f;
    default:return .20f;
    }
}
// The callback may return the nearest blocking geometric surface, or empty.
// Direct sound through real geometry is reduced. Reflections are reported as
// coefficients until the backend has a proper delay/reverb bus.
template<class Cast>
AcousticResult propagate(NorthStarAudioVector3 source,
                         NorthStarAudioVector3 listener,Cast&& cast,
                         float sound_speed=343.f) {
    if(!finite(source)||!finite(listener)||
       !std::isfinite(sound_speed)||sound_speed<=0.f)
        throw std::invalid_argument("Invalid acoustic source/listener/speed");
    const float dx=source.x-listener.x,dy=source.y-listener.y,
                dz=source.z-listener.z;
    const float d=std::sqrt(dx*dx+dy*dy+dz*dz);
    AcousticResult r{};
    r.delay_seconds=d/sound_speed;
    if(d<.015f)return r;
    auto const hit=cast(source,listener);
    if(hit) {
        r.obstacles=1;
        r.gain=transmission(hit->surface);
        r.high_frequency=std::clamp(r.gain*.65f,.06f,.75f);
        r.early_reflection=reflective(hit->surface)*.18f;
    }
    return r;
}
} // namespace northstarcpp::acoustics
