#pragma once
// Provider-independent Explosion / Fire / Weather systems and deterministic
// particle-pool fallback. Gameplay damage and physics are NOT owned by VFX.
// Every emitter and particle has a strict bound, stable seed, and life cycle.
// The graphics provider may replace the simulation through a GPU extension;
// the CPU fallback is explicit rather than disguised as GPU compute.
#include <northstarcpp/scene.hpp>
#include <northstarcpp/vfx_weather_contact.hpp>
#include <northstarcpp/sky_wind.hpp>
#include <northstarcpp/sky_surface_accumulation.hpp>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>
#include <string_view>

namespace northstarcpp::vfx {
enum class ParticleKind : std::uint8_t {
    spark=1, smoke=2, dust=3, flame=6, rain=7, snow=8,
    splash=9, ripple=10, fog=11, wet_patch=12, snow_cover=13
};
struct Particle {
    Vector3 position{0.f,0.f,0.f},velocity{0.f,0.f,0.f};
    Vector3 surface_normal{0.f,0.f,0.f}; // world-space impact orientation
    float age=0.f,lifetime=1.f,size=.03f,stretch=1.f;
    float damping=.2f,gravity=0.f;
    // Local, authored fine-scale motion; independent of frame rate.
    float turbulence=0.f;
    std::uint32_t seed=0;
    ParticleKind kind=ParticleKind::smoke;
};
struct ParticleVisual {
    Vector3 position{},motion{};
    float width=.04f,height=.04f,opacity=1.f,rotation=0.f;
    std::uint32_t color=0xffffff;
    std::uint8_t kind=2;
};
// Provider-neutral CCD contract: the physics backend resolves geometry,
// not the renderer or a fabricated ground plane.
struct ParticleSweepHit {
    float fraction=1.f;
    Vector3 normal{0.f,1.f,0.f};
    std::uint32_t material_id=0;
    std::uint32_t object_index=UINT32_MAX;
};
struct ParticleImpact {
    Vector3 position{},normal{0.f,1.f,0.f};
    ParticleKind kind=ParticleKind::rain;
    std::uint32_t seed=0;
    std::uint32_t material_id=0;
    std::uint32_t object_index=UINT32_MAX;
};
using ParticleSweep=std::function<std::optional<ParticleSweepHit>(
    Vector3 from,Vector3 to,float radius)>;

inline bool finite(Vector3 p) noexcept {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
inline std::uint32_t hash(std::uint32_t x) noexcept {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;
    x*=0x846ca68bu;x^=x>>16;return x;
}
inline float noise(std::uint32_t x) noexcept {
    return float(hash(x)&0xffffu)/65535.f*2.f-1.f;
}
class ParticlePool {
public:
    struct Stats {
        std::uint64_t admitted=0,evicted=0,expired=0,collided=0;
    };
    void set_budget(std::size_t count) {
        if(count<64 || count>65536)
            throw std::invalid_argument("VFX particle budget must be 64..65536");
        max_particles_=count;
        if(particles_.size()>count) {
            auto const excess=particles_.size()-count;
            particles_.erase(particles_.begin(),particles_.begin()+excess);
            stats_.evicted+=excess;
        }
    }
    bool spawn(Particle p) {
        if(!finite(p.position)||!finite(p.velocity)||!finite(p.surface_normal)||
           !std::isfinite(p.lifetime)||p.lifetime<.01f||p.lifetime>60.f||
           !std::isfinite(p.size)||p.size<.001f||p.size>5.f||
           !std::isfinite(p.damping)||p.damping<0||p.damping>100.f||
           !std::isfinite(p.gravity)||std::abs(p.gravity)>100.f||
           !std::isfinite(p.turbulence)||p.turbulence<0.f||p.turbulence>20.f)
            return false;
        if(particles_.size()>=max_particles_) {
            particles_.erase(particles_.begin());++stats_.evicted;
        }
        particles_.push_back(p);
        ++stats_.admitted;
        return true;
    }
    void set_wind(Vector3 meters_per_second) {
        if(!finite(meters_per_second)||
           std::abs(meters_per_second.x)>30.f||
           std::abs(meters_per_second.y)>30.f||
           std::abs(meters_per_second.z)>30.f)
            throw std::invalid_argument("Invalid particle wind vector");
        wind_=meters_per_second;
    }
    Vector3 wind() const noexcept {return wind_;}
    void advance(float seconds,ParticleSweep const& sweep={},
                 std::vector<ParticleImpact>* impact_events=nullptr) {
        if(!std::isfinite(seconds)||seconds<0||seconds>.25f)
            throw std::invalid_argument("Particle delta is outside [0,.25]");
        // Closed-form drag and gravitational integration means fixed seeds,
        // consistent progress and no growing variable-dt substep loop.
        for(auto& p:particles_) {
            const Vector3 before=p.position;
            const float drag=p.damping;
            const float displacement=drag>.0001f?
                -std::expm1(-drag*seconds)/drag:seconds;
            const float attenuation=std::exp(-drag*seconds);
            // Exact linear-drag + constant-gravity integral. The previous
            // 1/2*g*dt^2 term ignored drag and varied with frame subdivision.
            const float g_displacement=drag>.0001f?
                p.gravity*(seconds-displacement)/drag:
                .5f*p.gravity*seconds*seconds;
            p.position={
                p.position.x+p.velocity.x*displacement,
                p.position.y+p.velocity.y*displacement-g_displacement,
                p.position.z+p.velocity.z*displacement};
            p.velocity={
                p.velocity.x*attenuation,
                p.velocity.y*attenuation-p.gravity*displacement,
                p.velocity.z*attenuation};
            // Wind is an environmental field, not a permanent spawn impulse.
            // Fine turbulence is analytic in particle age/seed, avoiding
            // frame-dependent random samples and extra substeps.
            float wind_response=0.f;
            switch(p.kind) {
                case ParticleKind::smoke:wind_response=.78f;break;
                case ParticleKind::dust:wind_response=.66f;break;
                case ParticleKind::fog:wind_response=.90f;break;
                case ParticleKind::snow:wind_response=.70f;break;
                case ParticleKind::rain:wind_response=.20f;break;
                case ParticleKind::flame:wind_response=.18f;break;
                default:break;
            }
            p.position.x += wind_.x * wind_response * seconds;
            p.position.y += wind_.y * wind_response * seconds;
            p.position.z += wind_.z * wind_response * seconds;
            if (p.turbulence > 0.f) {
                // Integrate sinusoidal gust velocity over the whole step.
                // seconds <= .25 keeps each half-angle below .39 radians.
                auto gust_distance = [&](float frequency) {
                    float const half_angle = .5f * frequency * seconds;
                    float const x2 = half_angle * half_angle;
                    float const sinc = 1.f + x2 * (-1.f / 6.f + x2 / 120.f);
                    return p.turbulence * seconds * sinc;
                };
                float const phase = float(p.seed & 1023u) * .03125f;
                float const mid_age = p.age + seconds * .5f;
                p.position.x += gust_distance(3.1f) * std::sin(mid_age * 3.1f + phase);
                p.position.y += .25f * gust_distance(2.3f) * std::sin(mid_age * 2.3f + phase * 1.7f);
                p.position.z += gust_distance(2.7f) * std::cos(mid_age * 2.7f + phase * 1.3f);
            }
            // Swept volume CCD covers the entire frame displacement, including
            // authored turbulence and wind. No speculative y=0 ground plane.
            // A hit is resolved against Jolt/terrain/dynamic geometry by caller.
            if(sweep && (p.kind==ParticleKind::rain ||
                         p.kind==ParticleKind::snow ||
                         p.kind==ParticleKind::spark ||
                         p.kind==ParticleKind::dust ||
                         p.kind==ParticleKind::smoke ||
                         p.kind==ParticleKind::flame)) {
                const auto dx=p.position.x-before.x;
                const auto dy=p.position.y-before.y;
                const auto dz=p.position.z-before.z;
                const float distance2=dx*dx+dy*dy+dz*dz;
                if(distance2>1.e-10f && std::isfinite(distance2)) {
                    const float radius=std::clamp(p.size*.5f,.002f,.15f);
                    if(auto hit=sweep(before,p.position,radius)) {
                        const float f=hit->fraction;
                        const auto n=hit->normal;
                        const float len=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
                        if(std::isfinite(f)&&f>=0.f&&f<=1.f&&
                           finite(n)&&len>.001f) {
                            const Vector3 normal{n.x/len,n.y/len,n.z/len};
                            const Vector3 point{before.x+dx*f,
                                before.y+dy*f,before.z+dz*f};
                            p.position={point.x+normal.x*(radius+.002f),
                                point.y+normal.y*(radius+.002f),
                                point.z+normal.z*(radius+.002f)};
                            ++stats_.collided;
                            if(p.kind==ParticleKind::rain ||
                               p.kind==ParticleKind::snow) {
                                if(impact_events)
                                    impact_events->push_back(
                                        {point,normal,p.kind,p.seed,
                                         hit->material_id,hit->object_index});
                                p.age=p.lifetime;
                            } else {
                                const float vn=p.velocity.x*normal.x+
                                    p.velocity.y*normal.y+
                                    p.velocity.z*normal.z;
                                if(vn<0.f) {
                                    const float bounce=p.kind==ParticleKind::spark?
                                        .40f:0.f;
                                    const float friction=p.kind==ParticleKind::spark?
                                        .72f:.44f;
                                    const Vector3 tangent{
                                        p.velocity.x-normal.x*vn,
                                        p.velocity.y-normal.y*vn,
                                        p.velocity.z-normal.z*vn};
                                    p.velocity={
                                        tangent.x*friction-normal.x*vn*bounce,
                                        tangent.y*friction-normal.y*vn*bounce,
                                        tangent.z*friction-normal.z*vn*bounce};
                                }
                            }
                        }
                    }
                }
            }
            p.age+=seconds;
        }
        const auto before=particles_.size();
        particles_.erase(std::remove_if(particles_.begin(),particles_.end(),
            [](Particle const& p) {
                return p.age>=p.lifetime || !finite(p.position)||
                    !finite(p.velocity);
            }),particles_.end());
        stats_.expired+=before-particles_.size();
    }
    // Expired camera-relative weather cannot hang far behind after a teleport.
    // Only precipitation kinds are affected; fire/smoke/gameplay are preserved.
    void cull_weather(Vector3 listener) {
        particles_.erase(std::remove_if(particles_.begin(),particles_.end(),
            [listener](Particle const& p) {
                if(p.kind!=ParticleKind::rain&&p.kind!=ParticleKind::snow &&
                   p.kind!=ParticleKind::splash&&p.kind!=ParticleKind::ripple&&
                   p.kind!=ParticleKind::fog)
                    return false;
                return std::abs(p.position.x-listener.x)>32.f ||
                    std::abs(p.position.z-listener.z)>32.f ||
                    p.position.y<listener.y-5.f || p.position.y>listener.y+24.f;
            }),particles_.end());
    }
    void reset(){particles_.clear();stats_={};wind_={0.f,0.f,0.f};}
    std::vector<Particle> const& particles() const{return particles_;}
    Stats stats() const{return stats_;}
private:
    std::size_t max_particles_=4096;
    Stats stats_{};
    std::vector<Particle> particles_;
    Vector3 wind_{0.f,0.f,0.f};
};

class ExplosionSystem {
public:
    bool emit(ParticlePool& pool,Vector3 center,float radius,float intensity=1.f) {
        if(!finite(center)||!std::isfinite(radius) ||radius<.1f||radius>30.f||
           !std::isfinite(intensity)||intensity<.05f||intensity>5.f)
            return false;
        auto const seed=hash(++serial_);
        for(std::uint32_t i=0;i<64;++i) {
            const auto base=hash(seed+i*2654435761u);
            const auto az=(noise(base+1u)+1.f)*3.14159265f;
            const auto y=noise(base+2u);
            const auto planar=std::sqrt(std::max(0.f,1.f-y*y));
            const Vector3 dir{std::cos(az)*planar,y,std::sin(az)*planar};
            const bool ember=i<24,flame=i>=24&&i<40;
            const auto speed=(1.f+float(i%5)*.32f)*radius*intensity;
            Particle p{};
            p.seed=base;p.position=center;
            p.velocity={dir.x*speed,dir.y*speed,dir.z*speed};
            p.kind=ember?ParticleKind::spark:
                   flame?ParticleKind::flame:ParticleKind::smoke;
            p.size=ember?.008f:flame?.19f*radius:.10f*radius;
            p.lifetime=ember?.3f:flame?.42f:1.5f;
            p.gravity=ember?9.81f:0.f;
            p.damping=ember?2.f:flame?4.f:1.1f;
            pool.spawn(p);
        }
        return true;
    }
private:
    std::uint32_t serial_=0;
};

class FireSystem {
public:
    struct Source {
        std::uint64_t id=0;
        Vector3 position{};
        float radius=.25f,remaining=1.f,clock=0.f;
        std::uint32_t seed=0;
    };
    std::uint64_t start(Vector3 position,float radius,float lifetime) {
        if(!finite(position)||!std::isfinite(radius)||radius<.05f||
           radius>12.f||!std::isfinite(lifetime)||
           lifetime<.05f||lifetime>3600.f)
            throw std::invalid_argument("Invalid VFX fire source");
        if(sources_.size()>=64)sources_.erase(sources_.begin());
        const auto id=++sequence_;
        sources_.push_back({id,position,radius,lifetime,0.f,
            hash(std::uint32_t(id))});
        return id;
    }
    bool stop(std::uint64_t id) {
        auto it=std::find_if(sources_.begin(),sources_.end(),
            [id](auto const& s){return s.id==id;});
        if(it==sources_.end())return false;
        sources_.erase(it);return true;
    }
    void advance(ParticlePool& pool,float dt) {
        for(auto& s:sources_) {
            const float step=std::min(dt,s.remaining);
            s.clock+=step;s.remaining-=step;
            unsigned count=0;
            while(s.clock>=.05f && count++<5) {
                s.clock-=.05f;
                auto const n=hash(s.seed++);
                const auto dx=noise(n+1u)*s.radius;
                const auto dz=noise(n+2u)*s.radius;
                Particle p{};
                p.position={s.position.x+dx,s.position.y,
                            s.position.z+dz};
                p.velocity={dx*.5f,1.3f+s.radius, dz*.5f};
                p.seed=n;
                p.kind=(n&3u)==0u?ParticleKind::smoke:ParticleKind::flame;
                p.size=s.radius*(p.kind==ParticleKind::smoke?.45f:.28f);
                p.lifetime=p.kind==ParticleKind::smoke?2.f:.55f;
                p.damping=.7f;
                p.turbulence=p.kind==ParticleKind::smoke?.30f:.11f;
                pool.spawn(p);
            }
        }
        sources_.erase(std::remove_if(sources_.begin(),sources_.end(),
            [](auto const& s){return s.remaining<=0.f;}),sources_.end());
    }
    void clear(){sources_.clear();}
    std::size_t count() const{return sources_.size();}
private:
    std::uint64_t sequence_=0;
    std::vector<Source> sources_;
};

class WeatherSystem {
public:
    enum class Type :std::uint8_t { clear=0,rain=1,snow=2 };
    void configure(Type type,float intensity) {
        if(type>Type::snow||!std::isfinite(intensity)||
           intensity<0.f||intensity>1.f)
            throw std::invalid_argument("Invalid VFX precipitation");
        configure_mix(type==Type::rain?intensity:0.f,
                      type==Type::snow?intensity:0.f);
    }
    // One weather particle world can crossfade two precipitation types.
    // A rain-to-snow weather front must not abruptly swap particle types.
    void configure_mix(float rain,float snow) {
        if(!std::isfinite(rain)||!std::isfinite(snow)||
           rain<0.f||rain>1.f||snow<0.f||snow>1.f)
            throw std::invalid_argument("Weather blend values must be [0,1]");
        target_rain_=rain;target_snow_=snow;
        intensity_=std::max(rain,snow);
        type_=intensity_<.01f?Type::clear:
            rain>=snow?Type::rain:Type::snow;
    }
    void set_contacts(std::array<WeatherSurfaceContact,5> contacts) noexcept {
        contacts_=contacts;
    }
    void set_fog(float intensity) {
        if(!std::isfinite(intensity)||intensity<0.f||intensity>1.f)
            throw std::invalid_argument("Invalid weather fog");
        fog_=intensity;
    }
    Type type() const noexcept {return type_;}
    float intensity() const noexcept {return intensity_;}
    float rain_intensity() const noexcept {return target_rain_;}
    float snow_intensity() const noexcept {return target_snow_;}
    float current_intensity() const noexcept {
        return std::max(smoothed_rain_,smoothed_snow_);
    }
    float smoothed_rain() const noexcept{return smoothed_rain_;}
    float smoothed_snow() const noexcept{return smoothed_snow_;}
    void set_wind(float speed) {
        if(!std::isfinite(speed)||speed<0.f||speed>1.f)
            throw std::invalid_argument("Invalid VFX weather wind");
        wind_=speed;
    }
    void advance(ParticlePool& pool,Vector3 listener,float seconds) {
        if(!finite(listener)||!std::isfinite(seconds)||seconds<=0.f)return;
        pool.cull_weather(listener);
        const auto alpha=-std::expm1(-7.f*seconds);
        smoothed_rain_+=(target_rain_-smoothed_rain_)*alpha;
        smoothed_snow_+=(target_snow_-smoothed_snow_)*alpha;
        // Fixed per-second admission across frame rates, bounded to 64 total
        // spawn requests/frame even if both rain and snow are active.
        rain_acc_+=seconds*smoothed_rain_*160.f;
        snow_acc_+=seconds*smoothed_snow_*120.f;
        unsigned frame_budget=64u;
        auto const emit=[&](bool rain) {
            auto& acc=rain?rain_acc_:snow_acc_;
            auto const count=std::min(frame_budget,
                static_cast<unsigned>(std::max(0.f,acc)));
            acc-=float(count);
            frame_budget-=count;
            for(unsigned i=0;i<count;++i) {
                auto const seed=hash(++serial_);
                Particle p{};
                p.seed=seed;
                p.position={
                    listener.x+noise(seed+13u)*14.f,
                    listener.y+6.f+float((seed>>16)&7u),
                    listener.z+noise(seed+17u)*14.f};
                if(rain && (seed&3u)!=0u) {
                    for(unsigned n=0;n<contacts_.size();++n) {
                        auto const& contact=contacts_[(seed+n)%contacts_.size()];
                        if(!WeatherSurfaceAccumulation::valid_contact(contact))continue;
                        if(std::abs(contact.position.x-listener.x)>16.f ||
                           std::abs(contact.position.z-listener.z)>16.f ||
                           std::abs(contact.position.y-listener.y)>4.f)continue;
                        const float height=3.8f+float((seed>>16)&7u)*.40f;
                        const float fall_time=height/19.f;
                        const auto field=pool.wind();
                        p.position={contact.position.x+noise(seed+13u)*1.25f-field.x*.20f*fall_time,
                            contact.position.y+height,
                            contact.position.z+noise(seed+17u)*1.25f-field.z*.20f*fall_time};
                        break;
                    }
                }
                p.kind=rain?ParticleKind::rain:ParticleKind::snow;
                p.velocity={noise(seed+23u)*(rain?.9f:.35f)+wind_*65.f,
                    rain?-19.f:-1.8f,
                    noise(seed+29u)*(rain?.9f:.35f)+wind_*19.f};
                p.lifetime=rain?1.3f:9.f;
                p.size=rain?.003f:.027f;
                p.damping=0.f;
                p.turbulence=rain?0.f:.18f;
                pool.spawn(p);
            }
        };
        // Thin near-ground weather mist only at high authored fog levels.
        if(fog_>.35f) {
            fog_acc_+=seconds*(fog_-.35f)*21.f;
            const auto fog_count=std::min(2u,
                static_cast<unsigned>(std::max(0.f,fog_acc_)));
            fog_acc_-=float(fog_count);
            for(unsigned i=0;i<fog_count;++i) {
                auto const seed=hash(++serial_);
                Particle fog{};
                fog.kind=ParticleKind::fog;fog.seed=seed;
                fog.position={listener.x+noise(seed+5u)*7.f,
                    listener.y-1.f+noise(seed+11u)*.25f,
                    listener.z+noise(seed+17u)*7.f};
                fog.velocity={wind_*3.f,0.f,wind_*1.3f};
                fog.lifetime=2.1f;fog.size=.32f;fog.damping=.5f;
                fog.turbulence=.14f;
                pool.spawn(fog);
            }
        }
        // Interleave dominant and secondary type in separate accumulators.
        // Each pool admission remains finite even during mixed precipitation.
        if(smoothed_rain_>=smoothed_snow_) {emit(true);emit(false);}
        else {emit(false);emit(true);}
    }
    void reset() noexcept {
        type_=Type::clear;intensity_=target_rain_=target_snow_=0.f;
        smoothed_rain_=smoothed_snow_=rain_acc_=snow_acc_=wind_=0.f;
        fog_=fog_acc_=0.f;contacts_={};
    }
private:
    Type type_=Type::clear;
    float intensity_=0.f,target_rain_=0.f,target_snow_=0.f;
    float smoothed_rain_=0.f,smoothed_snow_=0.f;
    float rain_acc_=0.f,snow_acc_=0.f,wind_=0.f;
    float fog_=0.f,fog_acc_=0.f;
    std::array<WeatherSurfaceContact,5> contacts_{};
    std::uint32_t serial_=0;
};

class EngineVfxSystem {
public:
    bool explode(Vector3 pos,float radius,float intensity=1.f) {
        return explosions_.emit(particles_,pos,radius,intensity);
    }
    std::uint64_t ignite(Vector3 pos,float radius,float lifetime) {
        return fire_.start(pos,radius,lifetime);
    }
    bool extinguish(std::uint64_t handle){return fire_.stop(handle);}
    void precipitation(WeatherSystem::Type type,float intensity) {
        weather_.configure(type,intensity);
    }
    void precipitation_mix(float rain,float snow) {
        weather_.configure_mix(rain,snow);
    }
    void weather_wind(float speed){
        weather_.set_wind(speed);
        particles_.set_wind({speed*9.f,0.f,speed*3.f});
    }
    // World-space wind from the same authoritative SkyEnvironment field as
    // GPU clouds. Legacy scalar wind remains for older scripts only.
    void weather_wind(SkyWindSample const& sample){
        if(!std::isfinite(sample.x_mps)||!std::isfinite(sample.y_mps)||
           !std::isfinite(sample.z_mps)||
           !std::isfinite(sample.speed_mps)||sample.speed_mps<0.)
            throw std::invalid_argument("Invalid world-space VFX wind");
        surface_.set_wind_speed(
            std::clamp(float(sample.speed_mps),0.f,40.f));
        weather_.set_wind(0.f); // avoid adding a second legacy spawn impulse
        particles_.set_wind({std::clamp(float(sample.x_mps),-30.f,30.f),
                             std::clamp(float(sample.y_mps),-30.f,30.f),
                             std::clamp(float(sample.z_mps),-30.f,30.f)});
    }
    void weather_fog(float density){weather_.set_fog(density);}
    void weather_contacts(std::array<WeatherSurfaceContact,5> contacts) noexcept {
        contacts_=contacts;
        weather_.set_contacts(contacts);
    }
    void weather_surface_conditions(WeatherDeposition values) {
        if(!WeatherSurfaceAccumulation::valid(values))
            throw std::invalid_argument("Invalid world weather deposition");
        surface_conditions_=values;
    }
    WeatherSurfaceAccumulation const& surface_accumulation() const noexcept {
        return surface_;
    }
    void advance(float dt,Vector3 listener={},
                 ParticleSweep const& sweep={}) {
        if(!std::isfinite(dt)||dt<0.f||dt>.25f)
            throw std::invalid_argument("Invalid VFX simulation timestep");
        last_listener_=listener;
        fire_.advance(particles_,dt);
        weather_.advance(particles_,listener,dt);
        surface_.advance(dt,&surface_conditions_,listener.y);
        auto climate=surface_conditions_;
        // Use the smoothed, independently animated rain/snow blend,
        // not a one-frame target switch or an unrelated clock.
        climate.rain=weather_.smoothed_rain();
        climate.snow=weather_.smoothed_snow();
        for(auto const& contact:contacts_)
            surface_.deposit(contact,climate,dt);
        rain_audio_impacts_.clear();
        std::vector<ParticleImpact> hits;
        particles_.advance(dt,sweep,&hits);
        for(auto const& hit:hits) {
            // Contacts originate from swept physics, not an imaginary surface.
            const WeatherSurfaceContact contact{hit.position,hit.normal,true};
            surface_.deposit(contact,climate,dt);
            if(hit.kind==ParticleKind::rain) {
                if(rain_audio_impacts_.size()<96u)
                    rain_audio_impacts_.push_back(hit);
                Particle splash{};
                splash.kind=ParticleKind::splash;splash.seed=hit.seed;
                splash.surface_normal=hit.normal;
                splash.position={hit.position.x+hit.normal.x*.012f,
                    hit.position.y+hit.normal.y*.012f,
                    hit.position.z+hit.normal.z*.012f};
                splash.lifetime=.19f;splash.size=.14f;
                particles_.spawn(splash);
                if(hit.normal.y>.7f) {
                    Particle ripple{};
                    ripple.kind=ParticleKind::ripple;
                    ripple.seed=hit.seed+3u;
                    ripple.position={hit.position.x,
                        hit.position.y+.012f,hit.position.z};
                    ripple.lifetime=.65f;ripple.size=.31f;
                    particles_.spawn(ripple);
                }
            }
        }
    }
    std::vector<ParticleImpact> take_rain_audio_impacts() {
        std::vector<ParticleImpact> ready;
        ready.swap(rain_audio_impacts_);
        return ready;
    }
    std::vector<ParticleVisual> visuals(std::size_t limit=896u) const {
        std::vector<ParticleVisual> out;
        out.reserve(std::min(limit,particles_.particles().size()+10u));
        // Real world-anchored wet/snow fields survive a weather transition;
        // render only confirmed current camera-local surface samples.
        // These are cosmetic previews of physically based weather parameters,
        // not a replacement for deferred wet PBR material shading.
        for(auto const& contact:contacts_) {
            if(!WeatherSurfaceAccumulation::valid_contact(contact))continue;
            auto const surface=surface_.sample(contact.position);
            if(out.size()<limit && surface.wetness>.025f)
                out.push_back({{contact.position.x,contact.position.y+.014f,
                                   contact.position.z},{},
                    1.92f,1.92f,std::clamp(surface.wetness*.38f,0.f,.38f),
                    0.f,0xffffff,static_cast<std::uint8_t>(ParticleKind::wet_patch)});
            if(out.size()<limit && surface.snow_coverage>.025f)
                out.push_back({{contact.position.x,contact.position.y+.026f,
                                   contact.position.z},{},
                    1.92f,1.92f,std::clamp(surface.snow_coverage*.9f,0.f,.9f),
                    0.f,0xffffff,static_cast<std::uint8_t>(ParticleKind::snow_cover)});
        }
        // Show weather deposits at actual impact cells, not only at the
        // five camera probe samples. Keep the work bounded and camera-local.
        surface_.visit_visible(last_listener_,22.f,
            std::min<std::size_t>(128u,limit/3u),
            [&](Vector3 point,WeatherSurfaceSample surface) {
                for(auto const& probe:contacts_) {
                    if(WeatherSurfaceAccumulation::valid_contact(probe) &&
                       std::abs(probe.position.x-point.x)<.08f &&
                       std::abs(probe.position.y-point.y)<.08f &&
                       std::abs(probe.position.z-point.z)<.08f)return;
                }
                if(out.size()<limit && surface.wetness>.025f)
                    out.push_back({{point.x,point.y+.014f,point.z},{},
                        1.92f,1.92f,std::clamp(surface.wetness*.38f,0.f,.38f),
                        0.f,0xffffff,static_cast<std::uint8_t>(ParticleKind::wet_patch)});
                if(out.size()<limit && surface.snow_coverage>.025f)
                    out.push_back({{point.x,point.y+.026f,point.z},{},
                        1.92f,1.92f,std::clamp(surface.snow_coverage*.9f,0.f,.9f),
                        0.f,0xffffff,static_cast<std::uint8_t>(ParticleKind::snow_cover)});
            });
        // Newest events get priority during overload.
        for(auto it=particles_.particles().rbegin();
            it!=particles_.particles().rend()&&out.size()<limit;++it) {
            auto const& p=*it;
            const auto t=std::clamp(p.age/p.lifetime,0.f,1.f);
            const float fade_in=.25f+.75f*std::min(1.f,t/.08f);
            const float fade_out=std::clamp((1.f-t)/.22f,0.f,1.f);
            const float envelope=fade_in*fade_out;
            const auto opacity=envelope*(
                p.kind==ParticleKind::smoke?.48f:
                p.kind==ParticleKind::fog?.24f:
                p.kind==ParticleKind::ripple?.47f:
                p.kind==ParticleKind::splash?.78f:.9f);
            if(opacity<.012f)continue;
            const float width=p.kind==ParticleKind::ripple?
                p.size*(.20f+1.7f*t):
                p.kind==ParticleKind::fog?p.size*(.65f+2.1f*t):
                p.kind==ParticleKind::smoke?p.size*(.65f+1.9f*t):
                p.kind==ParticleKind::flame?p.size*(1.f-.40f*t):
                p.kind==ParticleKind::dust?p.size*(.75f+.75f*t):p.size;
            const std::uint32_t tint=
                p.kind==ParticleKind::smoke?0x9da9b5u:
                p.kind==ParticleKind::flame?0xffa45cu:
                p.kind==ParticleKind::spark?0xffd58bu:
                p.kind==ParticleKind::dust?0xc6b99au:
                p.kind==ParticleKind::fog?0xc2cdd9u:
                p.kind==ParticleKind::rain?0xa3c7e8u:0xffffffu;
            out.push_back({p.position,
                p.kind==ParticleKind::splash?p.surface_normal:p.velocity,width,
                p.kind==ParticleKind::rain?.20f:
                p.kind==ParticleKind::spark?.065f:
                p.kind==ParticleKind::ripple?width:p.size,
                opacity,float(hash(p.seed+101u)&1023u)*.006f,
                tint,static_cast<std::uint8_t>(p.kind)});
        }
        return out;
    }
    void reset() {
        particles_.reset();fire_.clear();
        weather_.reset();surface_.reset();
        contacts_={};surface_conditions_={};last_listener_={};
    }
    ParticlePool const& pool() const{return particles_;}
    ParticlePool& pool(){return particles_;}
    WeatherSystem const& weather() const{return weather_;}
    std::size_t active_fires() const{return fire_.count();}
private:
    ParticlePool particles_{};
    std::vector<ParticleImpact> rain_audio_impacts_;
    ExplosionSystem explosions_{};
    FireSystem fire_{};
    WeatherSystem weather_{};
    WeatherSurfaceAccumulation surface_{};
    Vector3 last_listener_{};
    WeatherDeposition surface_conditions_{};
    std::array<WeatherSurfaceContact,5> contacts_{};
};
} // namespace northstarcpp::vfx
