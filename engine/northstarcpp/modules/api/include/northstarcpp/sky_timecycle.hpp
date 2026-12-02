// NorthStarCpp вЂ” deterministic, provider-neutral environment timecycle.
// Reference-inspired design; original implementation, no third-party code copied.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace northstarcpp {

struct SkyTimeCycleValues {
    double sun_intensity=1.0;
    double moon_intensity=.25;
    double cloud_coverage=.3;
    double fog_density=0.0;
    double haze=.2;
    double star_density=.55;
};

struct SkyTimeCycleKey {
    double hour=0.0; // local solar hours, [0, 24)
    SkyTimeCycleValues values{};
};

// A configured curve is immutable. Copies sent to the render pipeline share
// the curve without copying or allocating per frame.
class SkyTimeCycle final {
public:
    static void validate(SkyTimeCycleValues const& v) {
        auto range=[](double x,double maximum,char const* name) {
            if(!std::isfinite(x)||x<0.0||x>maximum)
                throw std::invalid_argument(name);
        };
        range(v.sun_intensity,8.0,"timecycle sunIntensity");
        range(v.moon_intensity,4.0,"timecycle moonIntensity");
        range(v.cloud_coverage,1.0,"timecycle cloudCoverage");
        range(v.fog_density,.25,"timecycle fogDensity");
        range(v.haze,1.0,"timecycle haze");
        range(v.star_density,1.0,"timecycle starDensity");
    }

    void configure(std::vector<SkyTimeCycleKey> keys) {
        if(keys.empty() || keys.size()>64)
            throw std::invalid_argument("Timecycle needs 1..64 keys");
        for(auto const& key:keys) {
            if(!std::isfinite(key.hour)||key.hour<0.0||key.hour>=24.0)
                throw std::invalid_argument("Timecycle hour must be [0,24)");
            validate(key.values);
        }
        std::sort(keys.begin(),keys.end(),
                  [](auto const& a,auto const& b){return a.hour<b.hour;});
        for(std::size_t i=1;i<keys.size();++i)
            if(keys[i].hour-keys[i-1].hour<1.e-6)
                throw std::invalid_argument("Duplicate timecycle hour");
        // Strong exception guarantee: publish only fully validated curves.
        keys_=std::make_shared<const std::vector<SkyTimeCycleKey>>(std::move(keys));
    }

    void clear() noexcept {keys_.reset();clear_modifier(0.0);}
    bool configured() const noexcept {return bool(keys_);}
    bool has_modifier() const noexcept {return modifier_active_;}
    std::size_t key_count() const noexcept {return keys_?keys_->size():0;}

    void set_modifier(SkyTimeCycleValues target,double transition_seconds=0.0) {
        validate(target);
        validate_transition(transition_seconds);
        const auto current=current_modifier();
        const auto weight=current_weight();
        modifier_from_=modifier_active_?current:target;
        modifier_to_=target;
        strength_from_=modifier_active_?weight:0.0;
        strength_to_=1.0;
        transition_duration_=transition_seconds;
        transition_elapsed_=0.0;
        modifier_active_=true;
    }

    void clear_modifier(double transition_seconds) {
        validate_transition(transition_seconds);
        if(!modifier_active_)return;
        modifier_from_=current_modifier();
        modifier_to_=modifier_from_;
        strength_from_=current_weight();
        strength_to_=0.0;
        transition_duration_=transition_seconds;
        transition_elapsed_=0.0;
        if(transition_seconds==0.0)modifier_active_=false;
    }

    void advance(double delta_seconds) noexcept {
        if(!std::isfinite(delta_seconds)||delta_seconds<=0.0 ||
           !modifier_active_||transition_duration_<=0.0)return;
        transition_elapsed_=std::min(transition_duration_,
                                    transition_elapsed_+delta_seconds);
        if(transition_elapsed_>=transition_duration_ &&
           strength_to_==0.0)modifier_active_=false;
    }

    SkyTimeCycleValues evaluate(double hour,
                                SkyTimeCycleValues fallback) const noexcept {
        // Time is already validated by SkyEnvironment, but remain robust
        // for native C++ consumers and tools.
        if(!std::isfinite(hour))hour=0.0;
        hour=std::fmod(hour,24.0);
        if(hour<0.0)hour+=24.0;
        if(keys_ && !keys_->empty()) {
            auto const& keys=*keys_;
            if(keys.size()==1)fallback=keys.front().values;
            else {
                auto upper=std::upper_bound(keys.begin(),keys.end(),hour,
                    [](double value,SkyTimeCycleKey const& key){
                        return value<key.hour;
                    });
                auto const& right=upper==keys.end()?keys.front():*upper;
                auto const& left=upper==keys.begin()?keys.back():*(upper-1);
                const double start=upper==keys.begin()?left.hour-24.0:left.hour;
                const double stop=upper==keys.end()?right.hour+24.0:right.hour;
                const double position=(hour-start)/(stop-start);
                fallback=mix(left.values,right.values,smooth(position));
            }
        }
        if(modifier_active_)
            fallback=mix(fallback,current_modifier(),current_weight());
        return fallback;
    }
private:
    static void validate_transition(double seconds) {
        if(!std::isfinite(seconds)||seconds<0.0||seconds>3600.0)
            throw std::invalid_argument("Timecycle fade must be 0..3600 seconds");
    }
    static double smooth(double t) noexcept {
        t=std::clamp(t,0.0,1.0);
        return t*t*(3.0-2.0*t);
    }
    static SkyTimeCycleValues mix(SkyTimeCycleValues a,SkyTimeCycleValues b,
                                  double t) noexcept {
        auto lerp=[t](double x,double y){return x+(y-x)*t;};
        return {lerp(a.sun_intensity,b.sun_intensity),
                lerp(a.moon_intensity,b.moon_intensity),
                lerp(a.cloud_coverage,b.cloud_coverage),
                lerp(a.fog_density,b.fog_density),
                lerp(a.haze,b.haze),
                lerp(a.star_density,b.star_density)};
    }
    double transition_alpha() const noexcept {
        return transition_duration_<=0.0?1.0:
            smooth(transition_elapsed_/transition_duration_);
    }
    SkyTimeCycleValues current_modifier() const noexcept {
        const double alpha=transition_alpha();
        const double from_weight=(1.0-alpha)*strength_from_;
        const double to_weight=alpha*strength_to_;
        const double weight=from_weight+to_weight;
        // The base curve supplies the remaining weight. Blend the modifiers
        // in proportion to their contributions, including interrupted fades.
        return weight>0.0 ? mix(modifier_from_,modifier_to_,to_weight/weight)
                          : modifier_from_;
    }
    double current_weight() const noexcept {
        const double t=transition_alpha();
        return strength_from_+(strength_to_-strength_from_)*t;
    }

    std::shared_ptr<const std::vector<SkyTimeCycleKey>> keys_;
    SkyTimeCycleValues modifier_from_{},modifier_to_{};
    double strength_from_=0.0,strength_to_=0.0;
    double transition_duration_=0.0,transition_elapsed_=0.0;
    bool modifier_active_=false;
};
} // namespace northstarcpp
