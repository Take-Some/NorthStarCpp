#pragma once
// NorthStarCpp original, bounded, provider-neutral precipitation deposition.
// World-anchored weather surface state is independent from render frames,
// camera-local particle positions, Jolt, and game-specific material assets.
#include <northstarcpp/vfx_weather_contact.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace northstarcpp::vfx {
struct WeatherSurfaceSample {
    float wetness=0.f;           // 0..1 surface film
    float puddle_depth_mm=0.f;   // 0..15
    float snow_depth_cm=0.f;     // 0..50
    float snow_coverage=0.f;     // 0..1, microgeometry PBR input
    float roughness_scale=1.f;   // 1 (dry), decreases with wetness
    float albedo_scale=1.f;      // 1 (dry), decreases with wetness
};
struct WeatherDeposition {
    float rain=0.f;           // normalized precipitation rate
    float snow=0.f;           // normalized precipitation rate
    float ambient_celsius=12.f;
    float sunlight=0.5f;      // normalized irradiance
    float exposure=1.f;      // exposure after shelter/occlusion
    float drainage=0.5f;      // 0 impermeable, 1 freely drained
    float relative_humidity=.5f; // 0 dry, 1 saturated
};
class WeatherSurfaceAccumulation final {
public:
    static constexpr float cell_m=2.f;
    static constexpr std::size_t max_cells=8192u;
    static constexpr float snow_limit_cm=50.f;
    static constexpr float puddle_limit_mm=15.f;
    static bool valid(WeatherDeposition p) noexcept {
        const auto normal=[](float v){return std::isfinite(v)&&v>=0.f&&v<=1.f;};
        return normal(p.rain)&&normal(p.snow)&&normal(p.sunlight)&&
            normal(p.exposure)&&normal(p.drainage)&&normal(p.relative_humidity)&&
            std::isfinite(p.ambient_celsius) &&
            p.ambient_celsius>=-80.f&&p.ambient_celsius<=80.f;
    }
    static bool valid_contact(WeatherSurfaceContact const& p) noexcept {
        return p.valid && std::isfinite(p.position.x) &&
            std::isfinite(p.position.y) && std::isfinite(p.position.z) &&
            std::isfinite(p.normal.x) && std::isfinite(p.normal.y) &&
            std::isfinite(p.normal.z) &&p.normal.y>.5f &&
            std::abs(p.position.x)<1.e6f &&
            std::abs(p.position.y)<1.e6f &&
            std::abs(p.position.z)<1.e6f;
    }
    // Wall/floor overlap stays independent: a stacked street and balcony
    // never share moisture just because they have the same x,z.
    void set_wind_speed(float metres_per_second) {
        if(!std::isfinite(metres_per_second) || metres_per_second<0.f ||
           metres_per_second>40.f)
            throw std::invalid_argument("Invalid weather surface wind speed");
        wind_speed_mps_=metres_per_second;
    }
    float wind_speed() const noexcept {return wind_speed_mps_;}
    void advance(float dt, WeatherDeposition const* current=nullptr, float observer_y=0.f) {
        if(current && (!valid(*current)||!std::isfinite(observer_y)))
            throw std::invalid_argument("Invalid current surface climate");
        if(!std::isfinite(dt)||dt<0.f||dt>.25f)
            throw std::invalid_argument("Invalid surface weather timestep");
        now_+=dt;
        // No event == no deposition. Nevertheless evaporate/melt existing
        // water and snow even after a weather profile becomes clear.
        for(auto it=cells_.begin();it!=cells_.end();) {
            auto& c=it->second;
            if(current) {
                // All resident cells continue drying/melting without new rain
                // contacts. Preserve their own exposure and drainage.
                c.air_celsius=std::clamp(current->ambient_celsius-
                    .0065f*(c.position.y-observer_y),-80.f,80.f);
                c.sunlight=current->sunlight;
                c.humidity=current->relative_humidity;
            }
            // Faster air transport removes exposed water films more quickly.
            // Does not drain standing puddles instantaneously during gusts.
            const float evaporation=(.00018f+.00034f*c.sunlight)*
                (1.f+.18f*std::max(0.f,c.air_celsius-12.f))*
                (1.f+.028f*wind_speed_mps_)*
                (2.f*(1.f-c.humidity))*(.35f+.65f*c.exposure);
            c.water_mm=std::max(0.f,c.water_mm-evaporation*dt*1000.f);
            if(c.air_celsius>0.f && c.snow_cm>0.f) {
                const float melted=std::min(c.snow_cm,dt*
                    (.00019f*c.air_celsius+.00072f*c.sunlight));
                c.snow_cm-=melted;
                c.water_mm=std::min(puddle_limit_mm,
                    c.water_mm+melted*10.f);
            }
            if(now_-c.last_contact>1800.f &&
               c.water_mm<.03f && c.snow_cm<.01f)
                it=cells_.erase(it);
            else ++it;
        }
    }
    void deposit(WeatherSurfaceContact contact,
                 WeatherDeposition climate,float dt) {
        if(!valid(climate)||!std::isfinite(dt)||dt<0.f||dt>.25f)
            throw std::invalid_argument("Invalid surface weather deposition");
        if(!valid_contact(contact)||dt==0.f)return;
        auto const key=quantize(contact.position);
        auto found=cells_.find(key);
        if(found==cells_.end()) {
            if(climate.rain<=0.f && climate.snow<=0.f)return;
            if(cells_.size()>=max_cells)
                cells_.erase(std::min_element(cells_.begin(),cells_.end(),
                    [](auto const& a,auto const& b){
                        return a.second.last_contact<b.second.last_contact;
                    }));
            found=cells_.emplace(key,Cell{}).first;
        }
        auto& c=found->second;
        c.position=contact.position;
        c.sunlight=climate.sunlight;
        c.air_celsius=climate.ambient_celsius;
        c.humidity=climate.relative_humidity;
        c.exposure=climate.exposure;
        c.last_contact=now_;
        const float slope=std::clamp(contact.normal.y,0.f,1.f);
        const float trap=std::clamp(
            (slope-.5f)*2.f,0.f,1.f)*
            (1.f-.8f*climate.drainage);
        c.water_mm=std::min(puddle_limit_mm,
            c.water_mm+
            dt*climate.rain*climate.exposure*(2.8f+2.1f*trap));
        if(climate.ambient_celsius<=1.f) {
            c.snow_cm=std::min(snow_limit_cm,c.snow_cm+
                dt*climate.snow*climate.exposure*
                (.45f+.55f*slope)*.16f);
        }
        // Permeable/sloping surfaces release standing water more quickly.
        c.water_mm=std::max(0.f,c.water_mm-
            dt*(climate.drainage*.16f+(1.f-slope)*.28f));
    }
    WeatherSurfaceSample sample(Vector3 at) const noexcept {
        if(!std::isfinite(at.x)||!std::isfinite(at.y)||
           !std::isfinite(at.z)||std::abs(at.x)>=1.e6f||
           std::abs(at.y)>=1.e6f||std::abs(at.z)>=1.e6f)
            return {};
        auto const found=cells_.find(quantize(at));
        if(found==cells_.end())return {};
        const auto& c=found->second;
        WeatherSurfaceSample s{};
        s.puddle_depth_mm=std::clamp(c.water_mm,0.f,puddle_limit_mm);
        s.snow_depth_cm=std::clamp(c.snow_cm,0.f,snow_limit_cm);
        s.wetness=std::clamp(c.water_mm/2.2f,0.f,1.f);
        s.snow_coverage=std::clamp(c.snow_cm/3.0f,0.f,1.f);
        // Neutral PBR response values; scene materials may blend these
        // with authored YMAT values, preserving normals/metallic identity.
        s.roughness_scale=1.f-.52f*s.wetness;
        s.albedo_scale=1.f-.23f*s.wetness;
        return s;
    }
    // Only contacts with verified physical surfaces are stored. Render the
    // wet cells nearest the observer, not five fixed probe billboards.
    // This intentionally does not invent a ground plane for missing geometry.
    template<class Visitor>
    void visit_visible(Vector3 observer,float radius_m,std::size_t budget,
                       Visitor&& visitor) const {
        if(!std::isfinite(observer.x)||!std::isfinite(observer.y)||
           !std::isfinite(observer.z)||!std::isfinite(radius_m)||
           radius_m<=0.f||budget==0)return;
        const float r2=radius_m*radius_m;
        for(auto const& entry:cells_) {
            auto const& cell=entry.second;
            const auto dx=cell.position.x-observer.x;
            const auto dz=cell.position.z-observer.z;
            if(dx*dx+dz*dz>r2 ||
               std::abs(cell.position.y-observer.y)>7.f)continue;
            auto const sample_at_cell=sample(cell.position);
            if(sample_at_cell.wetness<=.025f &&
               sample_at_cell.snow_coverage<=.025f)continue;
            visitor(cell.position,sample_at_cell);
            if(--budget==0)break;
        }
    }
    std::size_t size() const noexcept{return cells_.size();}
    void reset() noexcept {cells_.clear();now_=0.f;wind_speed_mps_=0.f;}
private:
    struct Key {
        std::int32_t x=0,y=0,z=0;
        friend bool operator==(Key const& a,Key const& b) noexcept {
            return a.x==b.x&&a.y==b.y&&a.z==b.z;
        }
    };
    struct Hash {
        std::size_t operator()(Key const& v) const noexcept {
            auto h=std::uint64_t(std::uint32_t(v.x))*0x9e3779b185ebca87ull;
            h^=std::uint64_t(std::uint32_t(v.y))*0xc2b2ae3d27d4eb4full;
            h^=std::uint64_t(std::uint32_t(v.z))*0x165667b19e3779f9ull;
            return std::size_t(h^(h>>29));
        }
    };
    static Key quantize(Vector3 p) noexcept {
        return {std::int32_t(std::floor(p.x/cell_m)),
            std::int32_t(std::floor(p.y/cell_m)),
            std::int32_t(std::floor(p.z/cell_m))};
    }
    struct Cell {
        Vector3 position{};
        float water_mm=0.f,snow_cm=0.f;
        float sunlight=.5f,air_celsius=12.f;
        float humidity=.5f,exposure=1.f;
        float last_contact=0.f;
    };
    std::unordered_map<Key,Cell,Hash> cells_{};
    float now_=0.f;
    float wind_speed_mps_=0.f;
};
} // namespace northstarcpp::vfx
