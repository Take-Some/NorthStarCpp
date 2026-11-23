#include <northstarcpp/fps_weapon_effects.hpp>
#include <northstarcpp/physics.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace northstarcpp {
namespace {
constexpr float pi=3.14159265358979323846f;
bool finite(Vector3 v) {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
}
Vector3 normalize(Vector3 a) {
    // Double-precision hypot avoids overflow of large finite input vectors.
    auto const n=std::hypot(std::hypot(double(a.x),double(a.y)),double(a.z));
    if(!std::isfinite(n)||n<=.00001)return {0.f,0.f,1.f};
    return {float(double(a.x)/n),float(double(a.y)/n),float(double(a.z)/n)};
}
bool valid_direction(Vector3 a) {
    if(!finite(a))return false;
    auto const n=std::hypot(std::hypot(double(a.x),double(a.y)),double(a.z));
    return std::isfinite(n)&&n>=.5;
}
Vector3 cross(Vector3 a,Vector3 b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
float jitter(std::uint32_t seed) {
    seed^=seed>>16;seed*=0x7feb352du;
    seed^=seed>>15;seed*=0x846ca68bu;
    seed^=seed>>16;
    return float(seed&65535u)/65535.f*2.f-1.f;
}
float fadeout(float unit,float power) {
    auto const t=std::clamp(1.f-unit,0.f,1.f);
    return std::pow(t,power);
}
float smoothstep(float t) {
    t=std::clamp(t,0.f,1.f);
    return t*t*(3.f-2.f*t);
}
}
void FpsWeaponEffects::configure_budget(VfxBudget policy) {
    if(!valid_vfx_budget(policy))
        throw std::invalid_argument("Weapon VFX budget is outside supported limits");
    budget_=policy;
    if(bursts_.size()>budget_.max_emitters) {
        auto const excess=bursts_.size()-budget_.max_emitters;
        bursts_.erase(bursts_.begin(),bursts_.begin()+excess);
        telemetry_.evicted_emitters+=excess;
    }
    rebuild_visuals();
}
void FpsWeaponEffects::reset() {
    casings_.clear();
    bursts_.clear();
    visuals_.clear();
    debug_ray_.reset();debug_ray_age_=0.f;
    decals_.clear();
    world_vfx_.reset();
    rejected_casings_=0;
    sequence_=0;
    telemetry_={};
    // casing_sequence_ intentionally survives reset: physics bodies persist.
}
FpsWeaponEffects::Burst& FpsWeaponEffects::begin_event(
    Vector3 position,Vector3 direction,float duration,bool flash)
{
    if(bursts_.size()>=budget_.max_emitters) {
        bursts_.erase(bursts_.begin());
        ++telemetry_.evicted_emitters;
    }
    Burst next{};
    next.muzzle=position;
    next.direction=normalize(direction);
    next.right=normalize(Vector3{
        next.direction.z,0.f,-next.direction.x});
    if(std::abs(next.direction.y)>.98f)
        next.right=normalize(cross({0.f,0.f,1.f},next.direction));
    next.seed=std::uint32_t((++sequence_)*2654435761ull);
    next.expire_after=duration;
    next.muzzle_flash=flash;
    bursts_.push_back(std::move(next));
    return bursts_.back();
}
void FpsWeaponEffects::spawn_burst(Vector3 muzzle,Vector3 direction) {
    direction=normalize(direction);
    auto& burst=begin_event(muzzle,direction,1.50f,true);
    auto const right=burst.right;
    auto const up=normalize(cross(right,direction));
    // Each shot seeds a bounded set of independent particles. Every velocity,
    // lifetime and angular phase is fixed at birth, not re-randomized per frame.
    burst.particles.reserve(26);
    for(std::uint32_t i=0;i<12;++i) {
        auto const base=burst.seed+i*94103u;
        auto const azimuth=(jitter(base+11u)+1.f)*pi;
        auto const radial=0.75f+0.65f*(jitter(base+29u)+1.f);
        auto const speed=2.4f+2.6f*(jitter(base+47u)+1.f);
        Particle p{};
        p.kind=1;p.seed=base;
        p.origin=muzzle+direction*.012f;
        p.velocity=direction*speed+
            right*(std::cos(azimuth)*radial)+
            up*(std::sin(azimuth)*radial);
        p.start=float(i%5)*.0013f;
        p.life=.085f+.12f*(jitter(base+61u)+1.f)*.5f;
        p.width=.0035f+.0035f*(jitter(base+79u)+1.f)*.5f;
        p.stretch=.032f+.050f*(jitter(base+89u)+1.f)*.5f;
        p.rotation=azimuth;
        burst.particles.push_back(p);
    }
    for(std::uint32_t i=0;i<14;++i) {
        auto const base=burst.seed+i*21157u+0x5abf1e2fu;
        auto const azimuth=(jitter(base+13u)+1.f)*pi;
        Particle p{};
        p.kind=2;p.seed=base;
        p.origin=muzzle+direction*(.006f+.018f*(1.f+jitter(base+31u))*.5f);
        p.velocity=direction*(.18f+.55f*(1.f+jitter(base+37u))*.5f)+
            right*(std::cos(azimuth)*(.035f+.13f*(1.f+jitter(base+41u))))+
            up*(std::sin(azimuth)*.07f)+
            Vector3{0.f,.16f+.16f*(1.f+jitter(base+43u))*.5f,0.f};
        p.start=float(i%7)*.010f;
        p.life=.85f+.55f*(1.f+jitter(base+53u))*.5f;
        p.width=.023f+.012f*(1.f+jitter(base+67u))*.5f;
        p.stretch=.8f+.4f*(1.f+jitter(base+83u))*.5f;
        p.rotation=azimuth;
        burst.particles.push_back(p);
    }
    rebuild_visuals();
}
bool FpsWeaponEffects::emit_shot(Vector3 eye,Vector3 direction) {
    if(!finite(eye)||!valid_direction(direction))
        return false;
    direction=normalize(direction);
    auto const right=normalize(Vector3{direction.z,0.f,-direction.x});
    // Legacy camera-origin QA only; scripted weapons call emit_at() with
    // the animated, authored muzzle socket.
    spawn_burst(eye+direction*.65f+right*.11f-Vector3{0.f,.17f,0.f},
                direction);
    return true;
}
bool FpsWeaponEffects::emit_at(Vector3 muzzle,Vector3 direction) {
    if(!finite(muzzle)||!valid_direction(direction))
        return false;
    spawn_burst(muzzle,direction);
    return true;
}
bool FpsWeaponEffects::emit_impact(
    Vector3 position,Vector3 normal,Vector3 incoming,
    WeaponImpactSurface surface)
{
    if(!finite(position)||!valid_direction(normal)||
       !valid_direction(incoming)||
       static_cast<unsigned>(surface)>
           static_cast<unsigned>(WeaponImpactSurface::organic))
        return false;
    spawn_impact(position,normalize(normal),normalize(incoming),surface);
    return true;
}
void FpsWeaponEffects::spawn_impact(
    Vector3 position,Vector3 normal,Vector3 incoming,
    WeaponImpactSurface surface)
{
    // Impact VFX is purely a reaction to an existing physics hit. No ray
    // probes, damage, gameplay state or duplicate physical debris.
    auto& burst=begin_event(position,normal,2.30f,false);
    auto const right=burst.right;
    auto const up=normalize(cross(normal,right));
    auto const metal=surface==WeaponImpactSurface::metal;
    auto const glass=surface==WeaponImpactSurface::glass;
    auto const earth=surface==WeaponImpactSurface::soil;
    auto const wood=surface==WeaponImpactSurface::wood;
    auto const organic=surface==WeaponImpactSurface::organic;
    const unsigned sparks=metal?14u:glass?8u:earth||wood||organic?0u:5u;
    const unsigned dust=earth?15u:wood?12u:metal?3u:glass?3u:organic?4u:9u;
    burst.particles.reserve(sparks+dust+1);
    for(unsigned i=0;i<sparks+dust;++i) {
        const auto seed=burst.seed+uint32_t(i)*11753u;
        const auto a=(jitter(seed+7u)+1.f)*pi;
        const auto rise=.3f+.7f*(jitter(seed+13u)+1.f)*.5f;
        const auto lateral=right*std::cos(a)+up*std::sin(a);
        const bool spark=i<sparks;
        Particle p{};
        p.kind=spark?1:3;
        p.seed=seed;
        p.origin=position+normal*.008f;
        p.velocity=normal*(spark?(1.7f+2.f*rise):(.18f+.46f*rise))+
            lateral*(spark?(1.4f+1.8f*rise):(.16f+.5f*rise))-
            incoming*(spark?.05f:.02f);
        p.start=float(i%5)*(spark?.001f:.006f);
        p.life=spark?(.08f+.13f*(1.f+jitter(seed+19u))*.5f):
            (.30f+.70f*(1.f+jitter(seed+29u))*.5f);
        p.width=spark?.0028f+.003f*rise:.015f+.018f*rise;
        p.stretch=spark?.03f+.058f*rise:.4f+.5f*rise;
        p.rotation=a;
        burst.particles.push_back(p);
    }
    // Persistently register the actual physical hit independently of the
    // short-lived particle emitter. No secondary physics collision query.
    if(!glass && !organic) {
        const auto size=metal?.042f:earth?.065f:.055f;
        decals_.add(position,normal,size,size,180.f,
            static_cast<std::uint32_t>(surface));
    }
    // The world-space mark is short-lived and aligned to the actual hit
    // normal. It is not a projected persistent DecalManager replacement.
    if(!glass && !organic) {
        Particle p{};
        p.kind=5;p.seed=burst.seed;
        p.origin=position+normal*.003f;
        p.velocity=normal;
        p.life=2.20f;
        p.width=metal?.042f:earth?.065f:.055f;
        p.stretch=1.f;
        p.rotation=0.f;
        burst.particles.push_back(p);
    }
    rebuild_visuals();
}
bool FpsWeaponEffects::emit_tracer(Vector3 from,Vector3 to) {
    if(!finite(from)||!finite(to))return false;
    const auto delta=to-from;
    const auto length=std::hypot(
        std::hypot(double(delta.x),double(delta.y)),double(delta.z));
    if(!std::isfinite(length)||length<.02||length>100000.)return false;
    auto const direction=normalize(delta);
    debug_ray_=std::pair{from,to};debug_ray_age_=0.f;
    auto& burst=begin_event(from,direction,.060f,false);
    Particle p{};
    p.kind=4;p.seed=burst.seed;
    const auto travel=std::min(float(length)*.14f,6.f);
    p.origin=from+direction*travel;
    p.velocity=direction;
    p.life=.055f;
    p.width=.0035f;
    p.stretch=std::clamp(float(length)*.045f,.22f,1.35f);
    burst.particles.push_back(p);
    rebuild_visuals();
    return true;
}
bool FpsWeaponEffects::on_shot(PhysicsScene& physics,Vector3 eye,Vector3 direction) {
    if(!finite(eye)||!valid_direction(direction))return false;
    direction=normalize(direction);
    auto const right=normalize(Vector3{direction.z,0.f,-direction.x});
    auto const up=Vector3{0.f,1.f,0.f};
    auto const muzzle=eye+direction*.65f+right*.11f-up*.17f;
    if(!emit_shot(eye,direction))return false;
    constexpr std::size_t max_persistent_brass=2048;
    if(!physics.supports_runtime_entities()||
       casings_.size()>=max_persistent_brass) {
        ++rejected_casings_;
        return false;
    }
    SceneObject casing;
    casing.name="Pistol casing";
    casing.node.layer="Weapon debris";
    casing.node.id=0xF15A000000000000ull+(++casing_sequence_);
    casing.node.collision=true;
    casing.position=muzzle-right*.015f+up*.075f;
    casing.size=.042f;
    casing.node.scale={.65f,1.65f,.65f};
    casing.mass=.008f;
    casing.color=0xd5a742u;
    try {
        auto const index=physics.spawn_runtime(casing);
        casings_.push_back(index);
        auto const variation=jitter(std::uint32_t(sequence_));
        physics.apply_impulse(index,
            right*(.014f+variation*.002f)+
            up*(.011f+variation*.001f)-
            direction*.002f);
        return true;
    } catch(std::exception const& e) {
        if(rejected_casings_<3)
            std::fprintf(stderr,"[WARN] [engine.weaponfx] casing: %s\n",e.what());
        ++rejected_casings_;
        return false;
    }
}
void FpsWeaponEffects::advance(float dt,PhysicsScene const* physics) {
    if(!std::isfinite(dt)||dt<0.f||dt>.25f)
        throw std::invalid_argument("Weapon effect delta must be 0..0.25 s");
    decals_.advance(dt);
    if(debug_ray_ && (debug_ray_age_+=dt)>.30f)debug_ray_.reset();
    // CCD against authored Jolt/terrain collision and moving bodies.
    // A single swept sphere covers the full frame's particle displacement;
    // collision provider remains authoritative for filtering and normals.
    vfx::ParticleSweep sweep;
    if(physics) {
        const auto ignored=physics->controlled_index().value_or(
            static_cast<std::size_t>(-1));
        sweep=[physics,ignored](Vector3 from,Vector3 to,float radius)
            ->std::optional<vfx::ParticleSweepHit> {
            auto const hit=physics->supports_channel_queries()
                ?physics->sweep_sphere_channel(from,to,radius,3u,false,ignored)
                :physics->sweep_sphere(from,to,radius,ignored);
            if(!hit || hit->response!=2u)return std::nullopt;
            return vfx::ParticleSweepHit{hit->fraction,hit->normal,
                                        hit->material_id,hit->object_index};
        };
    }
    world_vfx_.advance(dt,vfx_listener_,sweep);
    for(auto& burst:bursts_)burst.age+=dt;
    bursts_.erase(std::remove_if(bursts_.begin(),bursts_.end(),
        [](Burst const& b){return b.age>=b.expire_after;}),bursts_.end());
    rebuild_visuals();
}
void FpsWeaponEffects::rebuild_visuals() {
    visuals_.clear();
    telemetry_.suppressed_this_frame=0;
    telemetry_.active_emitters=static_cast<std::uint32_t>(bursts_.size());
    auto const upper=std::min<std::size_t>(
        budget_.max_visuals_per_frame,bursts_.size()*36u);
    if(visuals_.capacity()<upper)visuals_.reserve(upper);
    // Newer emitters get visual priority during overload. The actual
    // simulated physics and persistent brass are never subject to this cap.
    auto accept=[this](WeaponFxVisual const& visual) {
        if(visuals_.size()<budget_.max_visuals_per_frame)
            visuals_.push_back(visual);
        else
            ++telemetry_.suppressed_this_frame;
    };
    for(auto it=bursts_.rbegin();it!=bursts_.rend();++it) {
        auto const& burst=*it;
        auto const age=burst.age;
        // Muzzle flash blooms for only 40-65ms, never a long-lived glowing
        // cube. The original socket is the center of the principal disc.
        if(burst.muzzle_flash && age<.065f) {
            auto const brightness=fadeout(age/.065f,1.8f);
            accept({burst.muzzle+burst.direction*.010f,
                {.14f*brightness,.14f*brightness,.03f},
                0xffe7b9u,0,brightness,{},0.f});
            accept({burst.muzzle+burst.direction*.055f,
                {.085f*brightness,.115f*brightness,.035f},
                0xffc45eu,0,brightness*.72f,{},pi*.25f});
        }
        for(auto const& p:burst.particles) {
            auto const t=age-p.start;
            if(t<0.f || t>=p.life)continue;
            const auto u=t/p.life;
            if(p.kind==1) {
                // Physically interpretable arc: fast forward/radial ejection,
                // velocity drag and Earth gravity. All positions are derived
                // analytically, so subframe hitches cannot change trajectories.
                constexpr float drag=6.f;
                auto const travel=(1.f-std::exp(-drag*t))/drag;
                const auto position=p.origin+p.velocity*travel-
                    Vector3{0.f,4.905f*t*t,0.f};
                const auto motion=p.velocity*std::exp(-drag*t)-
                    Vector3{0.f,9.81f*t,0.f};
                const auto opacity=.95f*fadeout(u,1.4f);
                const auto length=p.stretch*(.55f+.45f*(1.f-u));
                accept({position,{p.width,length,length},
                    0xff9d21u,1,opacity,motion,p.rotation});
            } else if(p.kind==2 || p.kind==3) {
                // Both weapon smoke and contact dust use deterministic
                // convection; contact dust rises faster and dissipates sooner.
                const auto contact=p.kind==3;
                const auto drag=contact?4.3f:2.4f;
                const auto drift=(1.f-std::exp(-drag*t))/drag;
                const auto swirl=(contact?.012f:.018f)*t*
                    (1.f+.3f*jitter(p.seed+101u));
                const auto pos=p.origin+p.velocity*drift+
                    Vector3{0.f,(contact?.17f:.095f)*t+
                        (contact?.035f:.070f)*t*t,0.f}+
                    burst.right*(swirl*std::sin(p.rotation+7.2f*t))+
                    Vector3{0.f,swirl*.55f*std::cos(p.rotation+5.3f*t),0.f};
                const auto expansion=p.width+
                    (contact?.058f:.095f)+
                    (contact?.040f:.042f)*p.stretch*
                    std::pow(u,.74f);
                const auto opacity=(contact?.47f:.30f)*
                    smoothstep(t/(contact?.025f:.095f))*
                    fadeout(u,contact?1.1f:1.45f);
                if(opacity<.006f)continue;
                accept({pos,{expansion,expansion,expansion},
                    contact?0x8b7965u:0x9d8b77u,p.kind,
                    opacity,{},p.rotation+.48f*t});
            } else if(p.kind==4) {
                // Optical tracer: never a second projectile or gameplay hit.
                const auto opacity=.62f*fadeout(u,1.6f);
                accept({p.origin,{p.width,p.stretch,p.width},
                    0xf1d4a3u,4,opacity,p.velocity,p.rotation});
            } else if(p.kind==5) {
                // Temporary impact mark; aligned to the collision normal by
                // the sprite builder, never a camera-facing glowing square.
                const auto opacity=.68f*fadeout(u,.48f);
                accept({p.origin,{p.width,p.width,p.width},
                    0x272323u,5,opacity,p.velocity,p.rotation});
            }
        }
    }
    // General effects run in independent domain systems. The Material V2
    // upload sees one bounded collection, not a second renderer scene pass.
    for(auto const& external:world_vfx_.visuals(budget_.max_visuals_per_frame)) {
        accept({external.position,
            {external.width,external.height,external.width},
            external.color,external.kind,external.opacity,
            external.motion,external.rotation});
    }
    telemetry_.suppressed_visuals+=telemetry_.suppressed_this_frame;
    telemetry_.active_visuals=static_cast<std::uint32_t>(visuals_.size());
    telemetry_.peak_visuals=std::max(telemetry_.peak_visuals,
        telemetry_.active_visuals);
}
}
