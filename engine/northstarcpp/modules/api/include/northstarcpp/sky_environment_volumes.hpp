// NorthStarCpp — deterministic, renderer-independent Environment Volumes.
#pragma once
#include "sky_timecycle.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace northstarcpp {
struct SkyWorldPoint {double x=0,y=0,z=0;};
enum class SkyVolumeKind : std::uint8_t {Weather,Interior,Underwater,Fog};
enum class SkyVolumeShape : std::uint8_t {Box,Sphere};
enum class SkyPrecipitation : std::uint8_t {None=0,Rain=1,Snow=2};

struct SkyEnvironmentVolume {
    std::string id;
    SkyVolumeKind kind=SkyVolumeKind::Weather;
    SkyVolumeShape shape=SkyVolumeShape::Box;
    SkyWorldPoint center{};
    SkyWorldPoint half_extents{5,5,5};
    double radius=5.0;
    double fade_distance=2.0;
    double strength=1.0;
    int priority=0;
    bool enabled=true;
    SkyPrecipitation precipitation=SkyPrecipitation::None;
    double precipitation_intensity=0.;
    SkyTimeCycleValues values{};
};

// Immutable, sorted volume table shared by copies of SkyEnvironment.
// No allocation or sorting in sample(). Thread-safe after publication.
class SkyEnvironmentVolumes final {
public:
    struct Result {
        SkyTimeCycleValues values{};
        std::uint32_t active_count=0;
        int top_priority=0;
        double top_weight=0.0;
    };
    static void validate(SkyEnvironmentVolume const& v) {
        if(v.id.empty() || v.id.size()>96 ||
           !std::all_of(v.id.begin(),v.id.end(),[](unsigned char c) {
               return (c>='a'&&c<='z') || (c>='A'&&c<='Z') ||
                      (c>='0'&&c<='9') || c=='-' || c=='_';
           }))throw std::invalid_argument("Invalid environment volume ID");
        auto finite=[](double x) noexcept {return std::isfinite(x);};
        if(!finite(v.center.x)||!finite(v.center.y)||!finite(v.center.z)||
           !finite(v.half_extents.x)||!finite(v.half_extents.y)||
           !finite(v.half_extents.z)||
           v.half_extents.x<=0 || v.half_extents.y<=0 || v.half_extents.z<=0 ||
           v.half_extents.x>100000 || v.half_extents.y>100000 ||
           v.half_extents.z>100000 ||
           !finite(v.radius)||v.radius<=0||v.radius>100000 ||
           !finite(v.fade_distance)||v.fade_distance<0||v.fade_distance>10000||
           !finite(v.strength)||v.strength<0||v.strength>1 ||
           v.priority<-10000||v.priority>10000 ||
           v.precipitation>SkyPrecipitation::Snow ||
           !finite(v.precipitation_intensity) ||
           v.precipitation_intensity<0. || v.precipitation_intensity>1. ||
           (v.precipitation!=SkyPrecipitation::None &&
            v.kind!=SkyVolumeKind::Weather))
            throw std::invalid_argument("Invalid environment volume geometry/priority");
        SkyTimeCycle::validate(v.values);
    }
    void configure(std::vector<SkyEnvironmentVolume> volumes) {
        if(volumes.size()>256)throw std::invalid_argument("Maximum 256 environment volumes");
        for(auto const& v:volumes)validate(v);
        std::sort(volumes.begin(),volumes.end(),[](auto const& a,auto const& b) {
            return a.priority==b.priority?a.id<b.id:a.priority<b.priority;
        });
        for(std::size_t i=1;i<volumes.size();++i)
            if(volumes[i-1].id==volumes[i].id)
                throw std::invalid_argument("Duplicate environment volume ID");
        // IDs are unique even across distinct priorities.
        for(std::size_t i=0;i<volumes.size();++i)
            for(std::size_t j=i+1;j<volumes.size();++j)
                if(volumes[i].id==volumes[j].id)
                    throw std::invalid_argument("Duplicate environment volume ID");
        volumes_=std::make_shared<const std::vector<SkyEnvironmentVolume>>(std::move(volumes));
    }
    void clear() noexcept {volumes_.reset();}
    std::size_t size() const noexcept {return volumes_?volumes_->size():0;}
    std::vector<SkyEnvironmentVolume> const& items() const noexcept {
        static const std::vector<SkyEnvironmentVolume> none;
        return volumes_?*volumes_:none;
    }

    struct KindWeights {
        double weather=0.0;
        double interior=0.0;
        double underwater=0.0;
        double fog=0.0;
    };
    // Non-allocating feedback channels for VFX, audio and PostFX consumers.
    // Highest local influence per kind avoids amplifying overlapping regions.
    KindWeights kind_weights(SkyWorldPoint position) const noexcept {
        KindWeights result{};
        if(!volumes_ || !std::isfinite(position.x) ||
           !std::isfinite(position.y) || !std::isfinite(position.z))
            return result;
        for(auto const& zone:*volumes_) {
            if(!zone.enabled)continue;
            auto const w=weight(zone,position)*zone.strength;
            switch(zone.kind) {
            case SkyVolumeKind::Weather:
                result.weather=std::max(result.weather,w);break;
            case SkyVolumeKind::Interior:
                result.interior=std::max(result.interior,w);break;
            case SkyVolumeKind::Underwater:
                result.underwater=std::max(result.underwater,w);break;
            case SkyVolumeKind::Fog:
                result.fog=std::max(result.fog,w);break;
            }
        }
        return result;
    }

    struct PrecipitationSample {double rain=0.,snow=0.;};
    // A priority group blends weather types before compositing over earlier
    // groups. Rain does not result from ordinary "weather" fog/mist zones.
    PrecipitationSample precipitation_at(SkyWorldPoint position) const noexcept {
        PrecipitationSample out{};
        if(!volumes_||!std::isfinite(position.x)||
           !std::isfinite(position.y)||!std::isfinite(position.z))
            return out;
        auto const& list=*volumes_;
        for(std::size_t i=0;i<list.size();) {
            const int priority=list[i].priority;
            double total=0.,rain=0.,snow=0.;
            for(;i<list.size()&&list[i].priority==priority;++i) {
                auto const& v=list[i];
                if(!v.enabled||v.kind!=SkyVolumeKind::Weather)continue;
                const double w=weight(v,position)*v.strength;
                if(w<=0.)continue;
                total+=w;
                if(v.precipitation==SkyPrecipitation::Rain)
                    rain+=w*v.precipitation_intensity;
                if(v.precipitation==SkyPrecipitation::Snow)
                    snow+=w*v.precipitation_intensity;
            }
            if(total<=0.)continue;
            const double alpha=std::min(1.,total);
            out.rain=out.rain*(1.-alpha)+alpha*rain/total;
            out.snow=out.snow*(1.-alpha)+alpha*snow/total;
        }
        return out;
    }

    struct Influence {
        std::string id;
        SkyVolumeKind kind=SkyVolumeKind::Weather;
        int priority=0;
        double weight=0.0;
    };
    // Allocating diagnostic path, never called from the frame-critical sampler.
    std::vector<Influence> diagnose(SkyWorldPoint position) const {
        std::vector<Influence> result;
        if(!volumes_ || !std::isfinite(position.x) ||
           !std::isfinite(position.y) || !std::isfinite(position.z))
            return result;
        result.reserve(volumes_->size());
        for(auto const& volume:*volumes_) {
            if(!volume.enabled)continue;
            auto const w=weight(volume,position)*volume.strength;
            if(w>0.0)
                result.push_back({volume.id,volume.kind,volume.priority,w});
        }
        return result;
    }

    Result sample(SkyWorldPoint position,SkyTimeCycleValues base) const noexcept {
        Result result{base};
        if(!volumes_ || !std::isfinite(position.x) ||
           !std::isfinite(position.y) || !std::isfinite(position.z))
            return result;
        auto const& list=*volumes_;
        for(std::size_t i=0;i<list.size();) {
            const int priority=list[i].priority;
            SkyTimeCycleValues acc{0,0,0,0,0,0};
            double total_weight=0.0;
            double fog_weight=0.0,fog_density=0.0;
            std::uint32_t active=0;
            for(;i<list.size() && list[i].priority==priority;++i) {
                auto const& volume=list[i];
                if(!volume.enabled)continue;
                const double w=weight(volume,position)*volume.strength;
                if(w<=0.0)continue;
                ++active;
                if(volume.kind==SkyVolumeKind::Fog) {
                    // Density-only influence; fog never dims the sun/moon
                    // or replaces TimeCycle colour/precipitation channels.
                    fog_weight+=w;
                    fog_density+=w*volume.values.fog_density;
                } else {
                    add_scaled(acc,volume.values,w);
                    total_weight+=w;
                }
            }
            if(total_weight<=0.0 && fog_weight<=0.0)continue;
            if(total_weight>0.0) {
                scale(acc,1.0/total_weight);
                result.values=lerp(result.values,acc,std::min(1.0,total_weight));
            }
            if(fog_weight>0.0) {
                const auto fade=std::min(1.0,fog_weight);
                result.values.fog_density+=
                    (fog_density/fog_weight-result.values.fog_density)*fade;
            }
            result.active_count+=active;
            result.top_priority=priority;
            result.top_weight=std::min(1.0,total_weight+fog_weight);
        }
        return result;
    }
private:
    static double smooth(double t) noexcept {
        t=std::clamp(t,0.0,1.0);return t*t*(3.0-2.0*t);
    }
    static double weight(SkyEnvironmentVolume const& v,SkyWorldPoint p) noexcept {
        const double dx=std::abs(p.x-v.center.x);
        const double dy=std::abs(p.y-v.center.y);
        const double dz=std::abs(p.z-v.center.z);
        double signed_distance=0.0;
        if(v.shape==SkyVolumeShape::Sphere) {
            signed_distance=std::hypot(dx,dy,dz)-v.radius;
        } else {
            const double x=dx-v.half_extents.x;
            const double y=dy-v.half_extents.y;
            const double z=dz-v.half_extents.z;
            signed_distance=std::hypot(std::max(0.0,x),
                                      std::max(0.0,y),
                                      std::max(0.0,z))+
                             std::min(0.0,std::max({x,y,z}));
        }
        if(v.fade_distance==0.0)return signed_distance<=0.0?1.0:0.0;
        return smooth(.5-signed_distance/(2.0*v.fade_distance));
    }
    static void add_scaled(SkyTimeCycleValues& dst,
                           SkyTimeCycleValues const& v,double t) noexcept {
        dst.sun_intensity+=v.sun_intensity*t;
        dst.moon_intensity+=v.moon_intensity*t;
        dst.cloud_coverage+=v.cloud_coverage*t;
        dst.fog_density+=v.fog_density*t;
        dst.haze+=v.haze*t;
        dst.star_density+=v.star_density*t;
    }
    static void scale(SkyTimeCycleValues& v,double t) noexcept {
        v.sun_intensity*=t;v.moon_intensity*=t;
        v.cloud_coverage*=t;v.fog_density*=t;
        v.haze*=t;v.star_density*=t;
    }
    static SkyTimeCycleValues lerp(SkyTimeCycleValues a,
                                    SkyTimeCycleValues b,double t) noexcept {
        auto mix=[t](double x,double y){return x+(y-x)*t;};
        return {mix(a.sun_intensity,b.sun_intensity),
                mix(a.moon_intensity,b.moon_intensity),
                mix(a.cloud_coverage,b.cloud_coverage),
                mix(a.fog_density,b.fog_density),
                mix(a.haze,b.haze),mix(a.star_density,b.star_density)};
    }
    std::shared_ptr<const std::vector<SkyEnvironmentVolume>> volumes_;
};
} // namespace northstarcpp
