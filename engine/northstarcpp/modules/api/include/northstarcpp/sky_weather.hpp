#pragma once
// NorthStarCpp original weather director: authored concepts, no third-party code.
// Provider-neutral environmental profiles, transitions and storm light envelope.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

namespace northstarcpp {

struct SkyWeatherValues {
    double cloud_coverage=0.0;
    double wind_speed=0.0;
    double fog_density=0.0;
    double haze=0.0;
    double sunlight_multiplier=1.0;
    double rain=0.0;
    double snow=0.0;
    double convective_clouds=0.0;
};
struct SkyWeatherBlend {
    SkyWeatherValues values{};
    double weight=0.0;
    double lightning=0.0;
};

class SkyWeatherDirector final {
public:
    static SkyWeatherValues preset(std::string_view name) {
        if(name=="clear") return {.06,.012,.006,.07,1.,0.,0.,0.};
        if(name=="scattered") return {.38,.018,.010,.19,.95,0.,0.,.20};
        if(name=="overcast") return {.84,.022,.032,.32,.63,0.,0.,.62};
        if(name=="rain") return {.92,.032,.055,.45,.45,.80,0.,.75};
        if(name=="storm") return {.98,.058,.090,.62,.30,1.,0.,1.};
        // Extreme sustained winds (approx. 40 m/s after SkyWindField conversion).
        // Kept separate from ordinary storm to avoid changing other projects.
        if(name=="hurricane") return {.99,.18,.095,.73,.20,1.,0.,1.};
        if(name=="snow") return {.92,.014,.060,.51,.47,0.,.78,.70};
        if(name=="fog") return {.66,.006,.120,.77,.35,0.,0.,.35};
        throw std::invalid_argument("Unknown engine.sky weather preset");
    }
    // Runtime-authored profiles. Values are normalized NorthStar presentation
    // inputs; external catalogs are validated/translated at the VFS boundary.
    void configure_authored_profiles(
        std::vector<std::pair<std::string,SkyWeatherValues>> profiles) {
        if(profiles.size()>128)
            throw std::invalid_argument("Too many authored weather profiles");
        std::unordered_map<std::string,SkyWeatherValues> incoming;
        incoming.reserve(profiles.size());
        auto in=[](double x,double lo,double hi){
            return std::isfinite(x)&&x>=lo&&x<=hi;};
        for(auto& entry:profiles) {
            auto const& n=entry.first;
            auto const& v=entry.second;
            if(n.size()<8 || n.size()>80 || n.compare(0,5,"rpf9/")!=0 ||
               !in(v.cloud_coverage,0,1) || !in(v.wind_speed,0,1) ||
               !in(v.fog_density,0,.25) || !in(v.haze,0,1) ||
               !in(v.sunlight_multiplier,0,8) || !in(v.rain,0,1) ||
               !in(v.snow,0,1) || !in(v.convective_clouds,0,1) ||
               !incoming.emplace(std::move(entry.first),v).second)
                throw std::invalid_argument("Invalid authored weather profile");
        }
        authored_.swap(incoming);
    }
    std::size_t authored_profile_count() const noexcept {return authored_.size();}
    static void validate_duration(double seconds) {
        if(!std::isfinite(seconds)||seconds<0.||seconds>3600.)
            throw std::invalid_argument("Weather transition must be 0..3600 s");
    }
    void set(std::string_view name,double seconds=0.) {
        validate_duration(seconds);
        const auto found=authored_.find(std::string(name));
        const auto next=found==authored_.end()?preset(name):found->second;
        from_=current();
        to_={next,1.,0.};
        duration_=seconds;elapsed_=0.;
    }
    void clear(double seconds=0.) {
        validate_duration(seconds);
        from_=current();
        to_={from_.values,0.,0.};
        duration_=seconds;elapsed_=0.;
    }
    void reset() noexcept {
        from_={};to_={};elapsed_=duration_=clock_=0.;
        authored_.clear();
    }
    void advance(double dt) noexcept {
        if(!std::isfinite(dt)||dt<=0.)return;
        // dt belongs to the existing world clock, not a second VFX clock.
        const double step=std::min(dt,3600.);
        clock_+=step;
        elapsed_=std::min(duration_,elapsed_+step);
    }
    SkyWeatherBlend current() const noexcept {
        const auto alpha=duration_<=0.?1.:
            smooth(elapsed_/duration_);
        auto mix=[alpha](double a,double b) {
            return a+(b-a)*alpha;
        };
        auto const& a=from_.values;
        auto const& b=to_.values;
        SkyWeatherBlend result{};
        result.weight=mix(from_.weight,to_.weight);
        result.values={
            mix(a.cloud_coverage,b.cloud_coverage),
            mix(a.wind_speed,b.wind_speed),
            mix(a.fog_density,b.fog_density),
            mix(a.haze,b.haze),
            mix(a.sunlight_multiplier,b.sunlight_multiplier),
            mix(a.rain,b.rain),mix(a.snow,b.snow),
            mix(a.convective_clouds,b.convective_clouds)};
        // Two short cloud-light bursts per deterministic ~17s storm cycle.
        // Only a lighting envelope: geometry/thunder are separate render/audio
        // consumers, and no artificial global camera shake occurs here.
        if(result.weight>.0 && result.values.rain>.5) {
            const double phase=std::fmod(clock_,17.);
            const double primary=flash_pulse(phase,9.1,.22);
            const double secondary=.44*flash_pulse(phase,9.47,.13);
            result.lightning=std::max(primary,secondary)*
                result.weight*std::clamp((result.values.convective_clouds-.65)/.35,0.,1.);
        }
        return result;
    }
    bool active() const noexcept {
        return current().weight>0.;
    }
private:
    static double smooth(double x) noexcept {
        x=std::clamp(x,0.,1.);
        return x*x*(3.-2.*x);
    }
    static double flash_pulse(double t,double start,double duration) noexcept {
        if(t<start||t>=start+duration)return 0.;
        const double u=(t-start)/duration;
        return u<.18?smooth(u/.18):
            std::exp(-4.5*(u-.18));
    }
    std::unordered_map<std::string,SkyWeatherValues> authored_;
    SkyWeatherBlend from_{},to_{};
    double elapsed_=0.,duration_=0.,clock_=0.;
};
} // namespace northstarcpp
