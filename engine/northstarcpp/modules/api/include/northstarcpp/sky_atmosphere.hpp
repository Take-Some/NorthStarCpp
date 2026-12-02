#pragma once
// Original world-space mesoscale weather model; all distances in metres,
// time in simulation seconds. No camera position enters cell evolution.
#include "sky_weather.hpp"
#include <memory>
#include <limits>
namespace northstarcpp {
enum class SkyAtmosphereKind : std::uint8_t {storm_cell,weather_front};
struct SkyAtmosphereFeature {
    SkyAtmosphereKind kind=SkyAtmosphereKind::storm_cell;
    std::uint32_t id=0;
    double x=0.,z=0.,velocity_x=0.,velocity_z=0.;
    double radius_m=1000.,radius_z_m=1000.,normal_x=1.,normal_z=0.;
    double strength=1.,duration_seconds=0.,cloud_base_m=2000.;
    double temperature_offset_c=-5.,pressure_offset_hpa=-8.,humidity=.95;
    double wind_mps=12.,updraft_mps=6.,downdraft_mps=4.;
    SkyWeatherValues weather=SkyWeatherDirector::preset("storm");
};
struct SkyAtmosphereSample {
    SkyWeatherBlend weather{};
    double temperature_offset_c=0.,pressure_offset_hpa=0.,humidity=.5;
    double x_mps=0.,y_mps=0.,z_mps=0.,influence=0.;
    std::uint32_t dominant_id=0;
};
struct SkyAtmosphereDischarge {
    std::uint32_t cell_id=0;
    double x=0.,z=0.,cloud_base_m=0.,seconds=0.;
};
inline double atmosphere_smooth(double x) noexcept {
    x=std::clamp(x,0.,1.);return x*x*(3.-2.*x);
}
inline bool valid_atmosphere_feature(SkyAtmosphereFeature const& f) noexcept {
    auto in=[](double x,double a,double b){return std::isfinite(x)&&x>=a&&x<=b;};
    auto const& w=f.weather;
    return f.id>0 && static_cast<unsigned>(f.kind)<=1 &&
        in(f.x,-1.e7,1.e7)&&in(f.z,-1.e7,1.e7)&&
        in(f.velocity_x,-100.,100.)&&in(f.velocity_z,-100.,100.)&&
        in(f.radius_m,10.,100000.)&&in(f.radius_z_m,10.,100000.)&&
        in(f.normal_x,-1.,1.)&&in(f.normal_z,-1.,1.)&&
        std::hypot(f.normal_x,f.normal_z)>.01&&
        in(f.strength,0.,1.)&&in(f.duration_seconds,0.,86400.)&&
        in(f.cloud_base_m,100.,15000.)&&in(f.temperature_offset_c,-40.,40.)&&
        in(f.pressure_offset_hpa,-100.,100.)&&in(f.humidity,0.,1.)&&
        in(f.wind_mps,0.,80.)&&in(f.updraft_mps,0.,50.)&&in(f.downdraft_mps,0.,50.)&&
        in(w.cloud_coverage,0.,1.)&&in(w.wind_speed,0.,1.)&&in(w.fog_density,0.,.25)&&
        in(w.haze,0.,1.)&&in(w.sunlight_multiplier,0.,8.)&&
        in(w.rain,0.,1.)&&in(w.snow,0.,1.)&&in(w.convective_clouds,0.,1.);
}
inline double atmosphere_lifecycle(SkyAtmosphereFeature const& f,double t) noexcept {
    if(t<0.)return 0.;
    if(f.duration_seconds==0.)return f.strength;
    const double ramp=std::min(60.,f.duration_seconds*.2);
    return f.strength*atmosphere_smooth(std::min(t,f.duration_seconds-t)/ramp);
}
struct SkyAtmosphereFrame {
    std::shared_ptr<std::vector<SkyAtmosphereFeature> const> features;
    double age_seconds=0.;
    bool active() const noexcept {return features&&!features->empty();}
    SkyAtmosphereSample at(double x,double y,double z) const noexcept {
        SkyAtmosphereSample out{};
        if(!active()||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z))return out;
        double total=0.,remaining=1.,dominant=0.;
        auto& w=out.weather.values;
        w.sunlight_multiplier=0.;
        out.humidity=0.;
        // A front blends its two air masses across its transition band.
        // Storm cells have finite footprints and an independent lifecycle.
        for(auto const& f:*features) {
            const double dx=x-(f.x+f.velocity_x*age_seconds);
            const double dz=z-(f.z+f.velocity_z*age_seconds);
            const double n=std::hypot(f.normal_x,f.normal_z);
            const double nx=f.normal_x/n,nz=f.normal_z/n;
            const double radius=std::hypot(dx/f.radius_m,dz/f.radius_z_m);
            const double spatial=f.kind==SkyAtmosphereKind::storm_cell?
                atmosphere_smooth(1.-radius):
                atmosphere_smooth(.5-(dx*nx+dz*nz)/(2.*f.radius_m));
            const double a=spatial*atmosphere_lifecycle(f,age_seconds);
            if(a<=0.)continue;
            remaining*=1.-a;total+=a;
            if(a>dominant||(a==dominant&&f.id<out.dominant_id)){
                dominant=a;out.dominant_id=f.id;
            }
            auto const& q=f.weather;
            w.cloud_coverage+=a*q.cloud_coverage;w.wind_speed+=a*q.wind_speed;
            w.fog_density+=a*q.fog_density;w.haze+=a*q.haze;
            w.sunlight_multiplier+=a*q.sunlight_multiplier;
            w.rain+=a*q.rain;w.snow+=a*q.snow;w.convective_clouds+=a*q.convective_clouds;
            out.temperature_offset_c+=a*f.temperature_offset_c;
            out.pressure_offset_hpa+=a*f.pressure_offset_hpa;
            out.humidity+=a*f.humidity;
            // Surface outflow and rising core are separate from the advection
            // velocity. The vertical envelope decays above the cloud base.
            const double h=std::hypot(dx,dz);
            if(f.kind==SkyAtmosphereKind::storm_cell) {
                const double rx=h>1.e-6?dx/h:0.,rz=h>1.e-6?dz/h:0.;
                const double vertical=std::clamp(1.-std::abs(y-f.cloud_base_m*.35)/
                    std::max(100.,f.cloud_base_m),0.,1.);
                const double core=atmosphere_smooth(1.-radius*3.);
                out.x_mps+=a*f.wind_mps*rx*(1.-core);
                out.z_mps+=a*f.wind_mps*rz*(1.-core);
                out.y_mps+=a*vertical*(f.updraft_mps*core-f.downdraft_mps*(1.-core));
            }else {
                out.x_mps+=a*f.wind_mps*nx;out.z_mps+=a*f.wind_mps*nz;
            }
        }
        if(total<=0.){out.humidity=.5;w.sunlight_multiplier=1.;return out;}
        const double k=1./total;
        w.cloud_coverage*=k;w.wind_speed*=k;w.fog_density*=k;w.haze*=k;
        w.sunlight_multiplier*=k;w.rain*=k;w.snow*=k;w.convective_clouds*=k;
        out.influence=1.-remaining;out.weather.weight=out.influence;
        out.temperature_offset_c*=k*out.influence;
        out.pressure_offset_hpa*=k*out.influence;out.humidity*=k;
        out.x_mps*=k*out.influence;out.y_mps*=k*out.influence;out.z_mps*=k*out.influence;
        return out;
    }
};
inline SkyWeatherBlend atmosphere_blend(SkyWeatherBlend base,SkyAtmosphereSample const& local) noexcept {
    const double a=base.weight*(1.-local.influence),b=local.influence;
    if(b<=0.)return base;
    const double sum=a+b,k=b/sum;
    auto mix=[k](double x,double y){return x+(y-x)*k;};
    auto const x=base.values,y=local.weather.values;
    base.values={mix(x.cloud_coverage,y.cloud_coverage),mix(x.wind_speed,y.wind_speed),
        mix(x.fog_density,y.fog_density),mix(x.haze,y.haze),
        mix(x.sunlight_multiplier,y.sunlight_multiplier),mix(x.rain,y.rain),
        mix(x.snow,y.snow),mix(x.convective_clouds,y.convective_clouds)};
    base.weight=sum;base.lightning*=1.-local.influence;return base;
}
inline double atmosphere_pressure(double altitude,double anomaly=0.) noexcept {
    return std::max(1.,1013.25*std::pow(1.-2.25577e-5*
        std::clamp(altitude,-500.,15000.),5.25588)+anomaly);
}
inline double atmosphere_dew_point(double t,double humidity) noexcept {
    const double a=17.62,b=243.12;
    const double g=std::log(std::clamp(humidity,.001,1.))+a*t/(b+t);
    return b*g/(a-g);
}
class SkyAtmosphere final {
public:
    void configure(std::vector<SkyAtmosphereFeature> features) {
        if(features.size()>256)throw std::invalid_argument("Too many atmosphere features");
        std::sort(features.begin(),features.end(),[](auto const& a,auto const& b){return a.id<b.id;});
        for(std::size_t i=0;i<features.size();++i)
            if(!valid_atmosphere_feature(features[i])||(i&&features[i].id==features[i-1].id))
                throw std::invalid_argument("Invalid or duplicate atmosphere feature");
        auto next=std::make_shared<std::vector<SkyAtmosphereFeature> const>(std::move(features));
        std::vector<Charge> charges(next->size());
        features_=std::move(next);charges_=std::move(charges);
        elapsed_=0.;tick_=0;events_.clear();
    }
    void reset() noexcept {features_.reset();charges_.clear();events_.clear();elapsed_=0.;tick_=0;}
    SkyAtmosphereFrame frame() const noexcept {return {features_,elapsed_};}
    std::vector<SkyAtmosphereDischarge> const& events() const noexcept {return events_;}
    void advance(double dt) {
        events_.clear();
        if(!features_||!std::isfinite(dt)||dt<=0.)return;
        elapsed_+=dt;
        const auto target=static_cast<std::uint64_t>(std::floor((elapsed_+1.e-9)*10.));
        // Charge integrates at fixed 10 Hz, independent of render tick.
        while(tick_<target) {
            const double t=double(++tick_)*.1;
            for(std::size_t i=0;i<features_->size();++i) {
                auto const& f=(*features_)[i];
                if(f.kind!=SkyAtmosphereKind::storm_cell)continue;
                auto& c=charges_[i];
                const double rate=atmosphere_lifecycle(f,t)*
                    std::clamp((f.weather.convective_clouds-.65)/.35,0.,1.)*
                    std::clamp((f.weather.rain-.5)/.5,0.,1.);
                c.value=std::max(0.,c.value+.1*(rate>0.?rate:-.35));
                const auto h=hash((std::uint64_t(f.id)<<32)^c.sequence);
                const double threshold=5.+7.*double(h&65535u)/65535.;
                if(c.value<threshold||rate<=0.)continue;
                c.value-=threshold;++c.sequence;
                const double angle=double((h>>16)&65535u)*6.283185307179586/65536.;
                const double radius=.45*std::sqrt(double((h>>32)&65535u)/65535.);
                events_.push_back({f.id,f.x+f.velocity_x*t+radius*f.radius_m*std::cos(angle),
                    f.z+f.velocity_z*t+radius*f.radius_z_m*std::sin(angle),
                    f.cloud_base_m,t});
            }
        }
    }
private:
    static std::uint64_t hash(std::uint64_t x) noexcept {
        x+=0x9e3779b97f4a7c15ULL;x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
        x=(x^(x>>27))*0x94d049bb133111ebULL;return x^(x>>31);
    }
    struct Charge{double value=0.;std::uint64_t sequence=0;};
    std::shared_ptr<std::vector<SkyAtmosphereFeature> const> features_;
    std::vector<Charge> charges_;std::vector<SkyAtmosphereDischarge> events_;
    double elapsed_=0.;std::uint64_t tick_=0;
};
}
