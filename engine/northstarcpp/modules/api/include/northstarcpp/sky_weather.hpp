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
        if(name=="overcast") return {.84,.022,.032,.32,.63,0.,0.,.24};
        if(name=="rain") return {.92,.032,.055,.45,.45,.80,0.,.75};
        if(name=="storm") return {.98,.058,.090,.62,.30,1.,0.,1.};
        // Extreme sustained winds (approx. 40 m/s after SkyWindField conversion).
        // Kept separate from ordinary storm to avoid changing other projects.
        if(name=="hurricane") return {.99,.18,.095,.73,.20,1.,0.,1.};
        if(name=="snow") return {.92,.014,.060,.51,.47,0.,.78,.30};
        if(name=="fog") return {.66,.006,.120,.77,.35,0.,0.,.12};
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
        storm_charge_=0.; storm_sequence_=0; stroke_time_=-1.e6;
    }
    void advance(double dt) noexcept {
        if(!std::isfinite(dt)||dt<=0.)return;
        // dt belongs to the existing world clock, not a second VFX clock.
        const double step=std::min(dt,3600.);
        // Integrate charge from storm conditions, rather than a periodic flash timer.
        // Bounded integration substeps keep discharge timing consistent at low FPS.
        double remaining=step;
        while(remaining>1.e-9) {
            const double h=std::min(remaining,.10);
            const double before=charging_rate(current());
            clock_+=h;
            elapsed_=std::min(duration_,elapsed_+h);
            const double after=charging_rate(current());
            const double rate=(before+after)*.5;
            storm_charge_=std::max(0.,storm_charge_+h*(rate>0.?rate:-.35));
            const double threshold=charge_threshold(storm_sequence_);
            if(rate>0. && storm_charge_>=threshold) {
                storm_charge_-=threshold;
                ++storm_sequence_;
                stroke_time_=clock_;
            }
            remaining-=h;
        }
    }
    SkyWeatherBlend current() const noexcept {
        const auto alpha=duration_<=0.?1.:
            smooth(elapsed_/duration_);
        const auto outgoing=from_.weight*(1.-alpha);
        const auto incoming=to_.weight*alpha;
        SkyWeatherBlend result{};
        result.weight=outgoing+incoming;
        // Blend the weighted contributions before the caller blends the
        // resulting weather against the scene. Inactive profiles contribute
        // no values, so a rain fade starts by increasing coverage.
        const auto value_alpha=result.weight>0.?incoming/result.weight:alpha;
        auto mix=[value_alpha](double a,double b) {
            return a+(b-a)*value_alpha;
        };
        auto const& a=from_.values;
        auto const& b=to_.values;
        result.values={
            mix(a.cloud_coverage,b.cloud_coverage),
            mix(a.wind_speed,b.wind_speed),
            mix(a.fog_density,b.fog_density),
            mix(a.haze,b.haze),
            mix(a.sunlight_multiplier,b.sunlight_multiplier),
            mix(a.rain,b.rain),mix(a.snow,b.snow),
            mix(a.convective_clouds,b.convective_clouds)};
        const double age=clock_-stroke_time_;
        if(storm_sequence_ && age>=0. && age<.46) {
            const double primary=flash_pulse(age,0.,.13);
            const double secondary=.55*flash_pulse(age,.17,.10);
            const double tertiary=.30*flash_pulse(age,.31,.09);
            result.lightning=std::max({primary,secondary,tertiary})*result.weight;
        }
        return result;
    }
    std::uint64_t storm_sequence() const noexcept {return storm_sequence_;}
    double storm_charge() const noexcept {return storm_charge_;}
    bool active() const noexcept {
        return current().weight>0.;
    }
private:
    static double charging_rate(SkyWeatherBlend const& w) noexcept {
        const double convection=std::clamp((w.values.convective_clouds-.65)/.35,0.,1.);
        const double rain=std::clamp((w.values.rain-.50)/.50,0.,1.);
        return w.weight*convection*rain;
    }
    static double charge_threshold(std::uint64_t sequence) noexcept {
        auto x=(sequence+1)*0x9e3779b97f4a7c15ULL;
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
        x=(x^(x>>27))*0x94d049bb133111ebULL;
        x^=x>>31;
        return 5.+7.*double(x&0xffffu)/65535.;
    }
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
    double storm_charge_=0.,stroke_time_=-1.e6;
    std::uint64_t storm_sequence_=0;
};
} // namespace northstarcpp
