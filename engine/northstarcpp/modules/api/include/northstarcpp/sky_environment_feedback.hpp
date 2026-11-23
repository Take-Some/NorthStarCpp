// NorthStarCpp: smooth local environment weights for independent consumers.
// World time belongs exclusively to SkyEnvironment; feedback has no clock.
#pragma once
#include "sky_environment.hpp"
#include <algorithm>
#include <cmath>
namespace northstarcpp {
struct SkyEnvironmentFeedbackState {
    double weather=0.0;
    double interior=0.0;
    double underwater=0.0;
    bool underwater_active=false;
};
class SkyEnvironmentFeedback final {
public:
    SkyEnvironmentFeedbackState const& state() const noexcept {return state_;}
    void reset() noexcept {state_={};}
    // Frame delta controls smoothing only. No simulation clock or GPU work.
    bool advance(SkyEnvironment const& sky,double frame_seconds) noexcept {
        auto const raw=sky.volumes().kind_weights(sky.observer());
        auto const dt=std::clamp(frame_seconds,0.0,.25);
        auto const response=1.0-std::exp(-8.0*dt);
        auto smooth=[response](double current,double target) noexcept {
            return std::clamp(current+(target-current)*response,0.0,1.0);
        };
        state_.weather=smooth(state_.weather,raw.weather);
        state_.interior=smooth(state_.interior,raw.interior);
        state_.underwater=smooth(state_.underwater,raw.underwater);
        const bool previous=state_.underwater_active;
        // Schmitt trigger prevents flapping along feathered volume boundaries.
        if(previous)state_.underwater_active=state_.underwater>0.35;
        else state_.underwater_active=state_.underwater>=0.55;
        return previous!=state_.underwater_active;
    }
private:
    SkyEnvironmentFeedbackState state_{};
};
} // namespace northstarcpp
