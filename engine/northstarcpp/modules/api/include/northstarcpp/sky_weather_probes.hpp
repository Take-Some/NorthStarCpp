#pragma once
// NorthStarCpp - original provider-neutral camera-local weather geometry probes.
// Reuses the bounded physics ground-probe queue; never performs synchronous
// Jolt/physics queries from the render thread.
#include <northstarcpp/physics.hpp>
#include <northstarcpp/vfx_weather_contact.hpp>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace northstarcpp {
class SkyWeatherProbes final {
public:
    static constexpr unsigned count=5;
    // Only an actual blocking overhead surface can shelter precipitation.
    static bool roof_hit(PhysicsGroundProbe const& hit,Vector3 observer) noexcept {
        return hit.hit && std::isfinite(hit.point.y) &&
            hit.point.y>=observer.y+.58f &&
            hit.point.y<=observer.y+4.9f;
    }
    static WeatherSurfaceContact ground_hit(
        PhysicsGroundProbe const& hit,Vector3 observer) noexcept {
        if(!hit.hit || !std::isfinite(hit.point.x) ||
           !std::isfinite(hit.point.y) || !std::isfinite(hit.point.z) ||
           !std::isfinite(hit.normal.y) ||hit.normal.y<.48f ||
           hit.point.y>observer.y+.35f ||
           hit.point.y<observer.y-3.6f)return {};
        return {hit.point,hit.normal,true};
    }
    void reset() noexcept {
        for(auto& slot:slots_)slot={};
        physics_=nullptr;previous_={};have_previous_=false;
        elapsed_=0.;exposure_=1.f;
    }
    float exposure() const noexcept{return exposure_;}
    std::array<WeatherSurfaceContact,count> contacts() const noexcept {
        std::array<WeatherSurfaceContact,count> result{};
        for(unsigned i=0;i<count;++i)
            if(!slots_[i].roof)result[i]=slots_[i].ground;
        return result;
    }
    // PhysicsScene runs queued rays after step(); results are consumed on a
    // later frame. High-frequency raw camera position is not used as a cache
    // key; the five sampling points are refreshed no more often than 4Hz.
    void update(PhysicsScene const* physics,Vector3 observer,
                float seconds,bool simulation_active) {
        if(!physics||!std::isfinite(observer.x)||
           !std::isfinite(observer.y)||!std::isfinite(observer.z)) {
            reset();return;
        }
        if(physics_!=physics) {
            reset();physics_=physics;
        }
        if(have_previous_) {
            const auto dx=double(observer.x)-previous_.x;
            const auto dy=double(observer.y)-previous_.y;
            const auto dz=double(observer.z)-previous_.z;
            if(dx*dx+dy*dy+dz*dz>144.) {
                // Old rays still complete in the physics bounded queue; the
                // published weather contact cannot follow a teleported camera.
                for(auto& slot:slots_) {
                    slot.ground={};
                    slot.roof=false;
                    slot.roof_valid=false;
                }
                exposure_=1.f;
            }
        }
        previous_=observer;have_previous_=true;
        for(auto& slot:slots_) {
            if(slot.ground_ticket) {
                if(auto hit=physics->consume_ground_probe(slot.ground_ticket)) {
                    slot.ground=ground_hit(*hit,slot.issued);
                    slot.ground_ticket=0;
                }
            }
            if(slot.roof_ticket) {
                if(auto hit=physics->consume_ground_probe(slot.roof_ticket)) {
                    slot.roof=roof_hit(*hit,slot.issued);
                    slot.roof_valid=true;slot.roof_ticket=0;
                }
            }
        }
        unsigned roof=0,sampled=0;
        for(auto const& slot:slots_)if(slot.roof_valid) {
            ++sampled;roof+=slot.roof?1u:0u;
        }
        const float target=sampled?1.f-float(roof)/float(sampled):1.f;
        const auto dt=std::clamp(seconds,0.f,.25f);
        // 200ms weather response filters probe latency and roof edge flicker.
        const auto alpha=1.f-std::exp(-7.f*dt);
        exposure_+=alpha*(target-exposure_);
        exposure_=std::clamp(exposure_,0.f,1.f);
        if(!simulation_active)return;
        elapsed_+=dt;
        if(elapsed_<.25f)return;
        elapsed_=0.f;
        const auto ignored=physics->controlled_index().value_or(
            static_cast<std::size_t>(-1));
        constexpr float offsets[count][2]={
            {0.f,0.f},{2.1f,0.f},{-2.1f,0.f},{0.f,2.1f},{0.f,-2.1f}};
        for(unsigned i=0;i<count;++i) {
            auto& slot=slots_[i];
            const Vector3 eye{observer.x+offsets[i][0],
                              observer.y,observer.z+offsets[i][1]};
            if(!slot.roof_ticket && !slot.ground_ticket)
                slot.issued=observer;
            if(!slot.roof_ticket)
                slot.roof_ticket=physics->enqueue_ground_probe(
                    {eye.x,eye.y+4.7f,eye.z},
                    {eye.x,eye.y+.7f,eye.z},2u,ignored);
            if(!slot.ground_ticket)
                slot.ground_ticket=physics->enqueue_ground_probe(
                    {eye.x,eye.y+.55f,eye.z},
                    {eye.x,eye.y-3.45f,eye.z},2u,ignored);
        }
    }
private:
    struct Slot {
        std::uint64_t ground_ticket=0,roof_ticket=0;
        Vector3 issued{};
        WeatherSurfaceContact ground{};
        bool roof=false,roof_valid=false;
    };
    PhysicsScene const* physics_=nullptr;
    std::array<Slot,count> slots_{};
    Vector3 previous_{};
    bool have_previous_=false;
    float elapsed_=0.f,exposure_=1.f;
};
} // namespace northstarcpp
