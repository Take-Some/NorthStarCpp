#pragma once
#include <northstarcpp/sky_wind.hpp>
#include <algorithm>
#include <cmath>

namespace northstarcpp {
struct SkyWindEventFlags {
    bool changed=false;
    bool gust_changed=false;
    bool gusting=false;
};

class SkyWindEvents {
public:
    SkyWindEventFlags update(SkyWindSample const& sample,double delta_seconds) noexcept {
        // A single event stream for the observer, at up to four updates per second.
        since_sample_+=std::clamp(delta_seconds,0.,.25);
        if(initialized_ && since_sample_<.25)return {};
        since_sample_=0.;
        const bool gust=sample.speed_mps>=1. &&
            sample.gust_multiplier>=(gusting_?1.08:1.16);
        const bool gust_changed=gust!=gusting_;
        const double velocity_delta=std::hypot(sample.x_mps-last_emitted_.x_mps,
            sample.z_mps-last_emitted_.z_mps);
        const bool stopped=(sample.speed_mps<=.001)!=(last_emitted_.speed_mps<=.001);
        const bool changed=!initialized_ || gust_changed || stopped || velocity_delta>=.35;
        initialized_=true;
        gusting_=gust;
        if(changed)last_emitted_=sample;
        return {changed,gust_changed,gust};
    }
    void reset() noexcept {*this={};}
private:
    SkyWindSample last_emitted_{};
    double since_sample_=0.;
    bool initialized_=false;
    bool gusting_=false;
};
} // namespace northstarcpp
