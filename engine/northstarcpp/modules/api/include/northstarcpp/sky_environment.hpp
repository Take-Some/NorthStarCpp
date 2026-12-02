// NorthStar Sky — renderer-neutral, deterministic game-world atmosphere.
// Authored YDD/YTD sky models are presentation assets, never a physics object.
// The native Sky state is independent of Vulkan/D3D12 and script ownership.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <stdexcept>
#include <vector>
#include "sky_blue_noise64.hpp"
#include "sky_timecycle.hpp"
#include "sky_environment_volumes.hpp"
#include "sky_weather.hpp"
#include "sky_wind.hpp"
#include "sky_cloud_profile.hpp"

namespace northstarcpp {
struct SkyDirection {float x=0.f,y=0.f,z=1.f;};
struct SkySettings {
    bool enabled=false;
    bool paused=false;
    bool sun=true;
    bool moon=true;
    bool stars=true;
    bool clouds=true;
    double time_of_day=12.0;        // local solar time, hours [0,24)
    double day_length_seconds=1200; // 20 real minutes per full day
    double latitude_degrees=42.0;   // axial declination and season honored
    int day_of_year=172;            // 1..365
    double moon_phase=.5;           // 0=new moon, .5=full moon
    double cloud_coverage=SkyCloudProfile::reference_coverage; // 0..1
    double cloud_speed=.015;        // texture UV units per real simulation second
    double wind_heading_degrees=45.; // 0=+Z, 90=+X
    double wind_gustiness=.35;       // 0..1, bounded temporal/spatial gusts
    double haze=.2;                 // 0..1
    double fog_density=0.;          // 0..0.25, scene units^-1; 0 disables aerial fog
    double sun_intensity=1.0;       // 0..8
    double moon_intensity=.25;      // 0..4
    double star_density=.55;        // 0..1
    std::string preset="sky-act2-watchtower-overcast";
};
struct SkyLightningStrike {
    std::uint64_t id=0;
    SkyWorldPoint position{}; // collision contact, or candidate before resolution
    double time_seconds=0.;
    SkyWorldPoint origin{}; // cloud-to-ground bolt origin
    bool resolved=false;
    std::uint32_t storm_cell_id=0;
};
struct SkySnapshot {
    SkySettings settings{};
    SkyDirection sun_direction{},moon_direction{};
    double sun_elevation_degrees=0;
    double moon_elevation_degrees=0;
    double moon_illumination=0;
    double sidereal_angle=0; // right ascension on the local meridian, radians
    double daylight=0;
    double cloud_offset=0;
    double flow_phase=0; // continuous wind advection
    SkyWindSample wind{}; // world-space wind at the observer, metres/second
    double wind_offset_x_m=0.,wind_offset_z_m=0.; // continuous displacement
    double rain_intensity=0, snow_intensity=0;
    double lightning_flash=0, convective_clouds=0;
    double air_temperature_celsius=20., relative_humidity=0.5;
    double pressure_hpa=1013.25,dew_point_celsius=10.;
    double atmosphere_influence=0.;
    std::uint32_t atmosphere_feature_id=0;
    SkyLightningStrike lightning_strike{};
    bool cloud_profile_active=false;
    std::array<SkyCloudLayer,SkyCloudProfile::max_layers> cloud_layers{};
    std::uint64_t revision=0;
    std::uint32_t active_volume_count=0;
    int top_volume_priority=0;
    double top_volume_weight=0.;
};

struct SkyLayerImage {
    std::uint32_t width=0,height=0;
    std::vector<std::uint8_t> rgba8;
    bool valid() const noexcept {
        return width>0 && height>0 &&
            rgba8.size()==std::size_t(width)*height*4u;
    }
};
struct SkyTextureLayers {
    SkyLayerImage atmosphere,cloud_projection,flow_phase,cloud_breakup;
    bool valid() const noexcept {
        return atmosphere.valid() && cloud_projection.valid() &&
            flow_phase.valid() && cloud_breakup.valid();
    }
};
class SkyEnvironment {
public:
    SkyEnvironment()=default;
    explicit SkyEnvironment(SkySettings settings){configure(settings);}
    SkySettings const& settings() const noexcept{return settings_;}
    SkyTimeCycle const& timecycle() const noexcept{return timecycle_;}
    SkyWeatherDirector const& weather() const noexcept{return weather_;}
    SkyAtmosphereFrame atmosphere_frame() const noexcept{return atmosphere_.frame();}
    void configure_atmosphere(std::vector<SkyAtmosphereFeature> features) {
        atmosphere_.configure(std::move(features));++revision_;
    }
    void clear_atmosphere() noexcept {atmosphere_.reset();++revision_;}
    SkyCloudProfile const& cloud_profile() const noexcept{return cloud_profile_;}
    void configure_cloud_profile(SkyCloudProfile profile) {
        if(!profile.configured())throw std::invalid_argument("Empty cloud profile");
        cloud_profile_=std::move(profile);++revision_;
    }
    void clear_cloud_profile() noexcept {cloud_profile_.clear();++revision_;}
    void configure_weather_profiles(std::vector<std::pair<std::string,SkyWeatherValues>> profiles) {
        weather_.configure_authored_profiles(std::move(profiles));++revision_;
    }
    void set_weather_preset(std::string_view name,double fade=0.) {
        weather_.set(name,fade);++revision_;
    }
    void clear_weather_preset(double fade=0.) {
        weather_.clear(fade);++revision_;
    }
    SkyEnvironmentVolumes const& volumes() const noexcept{return volumes_;}
    void configure_volumes(std::vector<SkyEnvironmentVolume> volumes) {
        volumes_.configure(std::move(volumes)); ++revision_;
    }
    void clear_volumes() noexcept {volumes_.clear();++revision_;}
    void set_observer(SkyWorldPoint location) {
        if(!std::isfinite(location.x)||!std::isfinite(location.y)||
           !std::isfinite(location.z))throw std::invalid_argument("Invalid sky observer");
        if(observer_.x!=location.x||observer_.y!=location.y||observer_.z!=location.z) {
            observer_=location;++revision_;
        }
    }
    SkyWorldPoint observer() const noexcept{return observer_;}
    SkyLightningStrike lightning_strike() const noexcept{return lightning_strike_;}
    // Retain events beyond their visual lifetime so all subscribers can observe
    // the same resolved IDs, including the slower acoustic polling loop.
    std::vector<SkyLightningStrike> const& lightning_strikes() const noexcept{return lightning_strikes_;}
    bool resolve_lightning_strike(std::uint64_t id,SkyWorldPoint hit) {
        auto found=std::find_if(lightning_strikes_.begin(),lightning_strikes_.end(),
            [id](auto const& strike){return strike.id==id;});
        if(!id || found==lightning_strikes_.end() || found->resolved ||
           !std::isfinite(hit.x)||!std::isfinite(hit.y)||!std::isfinite(hit.z) ||
           std::max({std::abs(hit.x),std::abs(hit.y),std::abs(hit.z)})>1.e6)
            return false;
        found->position=hit;
        found->resolved=true;
        if(lightning_strike_.id==id)lightning_strike_=*found;
        ++revision_;
        return true;
    }
    void register_lightning_strike(SkyWorldPoint hit) {
        if(!std::isfinite(hit.x)||!std::isfinite(hit.y)||!std::isfinite(hit.z)||
           std::max({std::abs(hit.x),std::abs(hit.y),std::abs(hit.z)})>1.e6)
            throw std::invalid_argument("Invalid lightning strike position");
        append_lightning({++next_lightning_id_,hit,elapsed_seconds_,
            {hit.x,hit.y+1700.,hit.z},true});
        ++revision_;
    }
    SkyWindFrame wind_frame() const noexcept {
        return wind_frame(wind_speed(weather_.current()));
    }
    SkyWindSample wind_at(SkyWorldPoint location) const noexcept {
        return wind_frame().at(location.x,location.y,location.z);
    }
    // Sources are gameplay events or placed weather volumes, not renderer assets.
    // Snapshot ownership prevents use-after-free when a simulation frame is copied.
    void configure_wind_sources(std::vector<SkyWindSource> sources) {
        if(sources.size()>4096)
            throw std::invalid_argument("Too many active wind emitters");
        for(auto const& source:sources)
            if(!valid_wind_source(source))
                throw std::invalid_argument("Invalid local wind emitter");
        wind_sources_=std::make_shared<std::vector<SkyWindSource> const>(
            std::move(sources));
        ++revision_;
    }
    void clear_wind_sources() noexcept {wind_sources_.reset();++revision_;}
    std::size_t wind_source_count() const noexcept {
        return wind_sources_?wind_sources_->size():0u;
    }
    void configure_timecycle(std::vector<SkyTimeCycleKey> keys) {
        timecycle_.configure(std::move(keys)); ++revision_;
    }
    void clear_timecycle() noexcept {timecycle_.clear();++revision_;}
    void set_timecycle_modifier(SkyTimeCycleValues values,double fade_seconds=0.) {
        timecycle_.set_modifier(values,fade_seconds);++revision_;
    }
    void clear_timecycle_modifier(double fade_seconds=0.) {
        timecycle_.clear_modifier(fade_seconds);++revision_;
    }
    void configure(SkySettings next) {
        validate(next);
        settings_=next;
        ++revision_;
    }
    void reset() noexcept {settings_=SkySettings{};elapsed_days_=0;elapsed_seconds_=0;wind_distance_=0;wind_offset_x_m_=wind_offset_z_m_=0;weather_.reset();atmosphere_.reset();timecycle_.clear();volumes_.clear();cloud_profile_.clear();wind_sources_.reset();observer_={};lightning_strike_={};lightning_strikes_.clear();next_lightning_id_=0;last_auto_lightning_seconds_=-1000.;++revision_;}
    void set_time(double hour) {
        if(!std::isfinite(hour)||hour<0||hour>=24)
            throw std::invalid_argument("Sky time must be [0,24) hours");
        settings_.time_of_day=hour;++revision_;
    }
    void advance(double delta_seconds) {
        if(!std::isfinite(delta_seconds)||delta_seconds<0||delta_seconds>1)
            throw std::invalid_argument("Sky delta must be [0,1] seconds");
        if(settings_.paused||!settings_.enabled||delta_seconds==0)return;
        // A weather fade may finish inside one caller tick. Advance all sky
        // state together so its wind integral and lightning events see the
        // intermediate weather, even after a one-second simulation hitch.
        // The public delta limit bounds this to at most 60 internal steps.
        const auto steps=static_cast<unsigned>(std::ceil(delta_seconds*60.));
        const double step=delta_seconds/static_cast<double>(steps);
        for(unsigned i=0;i<steps;++i)advance_step(step);
    }
    SkySnapshot snapshot() const noexcept {return snapshot_at(observer_);}
    SkySnapshot snapshot_at(SkyWorldPoint observer,bool spatial=true) const noexcept {
        SkySnapshot s{};s.settings=settings_;
        const auto local_atmosphere=spatial?atmosphere_.frame().at(observer.x,observer.y,observer.z):SkyAtmosphereSample{};
        s.atmosphere_influence=local_atmosphere.influence;
        s.atmosphere_feature_id=local_atmosphere.dominant_id;
        s.lightning_strike=lightning_strike_;
        if(timecycle_.configured()||timecycle_.has_modifier()) {
            const auto values=timecycle_.evaluate(settings_.time_of_day,
                {settings_.sun_intensity,settings_.moon_intensity,
                 settings_.cloud_coverage,settings_.fog_density,
                 settings_.haze,settings_.star_density});
            s.settings.sun_intensity=values.sun_intensity;
            s.settings.moon_intensity=values.moon_intensity;
            s.settings.cloud_coverage=values.cloud_coverage;
            s.settings.fog_density=values.fog_density;
            s.settings.haze=values.haze;
            s.settings.star_density=values.star_density;
        }
        // Global weather after TimeCycle, but before spatial overrides.
        const auto weather=atmosphere_blend(weather_.current(),local_atmosphere);
        if(weather.weight>0.) {
            const auto k=weather.weight;
            auto mix=[k](double a,double b){return a+(b-a)*k;};
            s.settings.cloud_coverage=mix(s.settings.cloud_coverage,
                                         weather.values.cloud_coverage);
            s.settings.cloud_speed=mix(s.settings.cloud_speed,
                                      weather.values.wind_speed);
            s.settings.fog_density=mix(s.settings.fog_density,
                                      weather.values.fog_density);
            s.settings.haze=mix(s.settings.haze,weather.values.haze);
            s.settings.sun_intensity*=mix(1.,weather.values.sunlight_multiplier);
            s.rain_intensity=weather.values.rain*k;
            s.snow_intensity=weather.values.snow*k;
            s.convective_clouds=weather.values.convective_clouds*k;
            s.lightning_flash=weather.lightning;
        }
        if(atmosphere_.frame().active()) {
            s.lightning_flash=0.;
            for(auto const& strike:lightning_strikes_) {
                const double age=elapsed_seconds_-strike.time_seconds;
                if(strike.storm_cell_id && age>=0. && age<.46) {
                    const double distance=std::hypot(strike.origin.x-observer.x,strike.origin.z-observer.z);
                    s.lightning_flash=std::min(1.,s.lightning_flash+
                        std::exp(-distance/2500.)*std::exp(-age*9.));
                }
            }
        }
        if(volumes_.size()) {
            const auto local=volumes_.precipitation_at(observer);
            s.rain_intensity=std::max(s.rain_intensity,local.rain);
            s.snow_intensity=std::max(s.snow_intensity,local.snow);
            auto const effective=volumes_.sample(observer,
                {s.settings.sun_intensity,s.settings.moon_intensity,
                 s.settings.cloud_coverage,s.settings.fog_density,
                 s.settings.haze,s.settings.star_density});
            s.settings.sun_intensity=effective.values.sun_intensity;
            s.settings.moon_intensity=effective.values.moon_intensity;
            s.settings.cloud_coverage=effective.values.cloud_coverage;
            s.settings.fog_density=effective.values.fog_density;
            s.settings.haze=effective.values.haze;
            s.settings.star_density=effective.values.star_density;
            s.active_volume_count=effective.active_count;
            s.top_volume_priority=effective.top_priority;
            s.top_volume_weight=effective.top_weight;
        }
        if(cloud_profile_.configured()) {
            s.cloud_profile_active=true;
            s.cloud_layers=cloud_profile_.effective_layers(s.settings.cloud_coverage);
            // The fallback renderer and ambient queries see the same
            // combined occupied fraction as the individual GPU bands.
            s.settings.cloud_coverage=SkyCloudProfile::aggregate_coverage(s.cloud_layers);
            auto const& anvil=s.cloud_layers[static_cast<std::size_t>(SkyCloudBand::Anvil)];
            if(anvil.enabled && anvil.density>0.) {
                // An authored anvil defines the default scene morphology.
                // Active weather takes over as its blend weight increases.
                s.convective_clouds=std::min(1.,s.convective_clouds+
                    anvil.coverage*(1.-weather.weight));
            }
        }
        constexpr double pi=3.14159265358979323846;
        const double lat=s.settings.latitude_degrees*pi/180;
        constexpr double obliquity=23.44*pi/180.;
        // Include the fraction of the calendar day for continuity at midnight.
        const double seasonal_day=s.settings.day_of_year+
            (s.settings.time_of_day-12.)/24.;
        const double solar_longitude=2.*pi*(seasonal_day-81.)/365.;
        const double lunar_longitude=solar_longitude+2.*pi*s.settings.moon_phase;
        const double hour=(s.settings.time_of_day-12.)*pi/12.;
        // Approximate the lunar orbit in the ecliptic plane. The same solar
        // elongation controls the rise/set times and the visible terminator.
        const auto right_ascension=[=](double longitude) {
            return std::atan2(std::cos(obliquity)*std::sin(longitude),
                              std::cos(longitude));
        };
        const auto declination=[=](double longitude) {
            return std::asin(std::sin(obliquity)*std::sin(longitude));
        };
        auto vector=[&](double angle,double tilt)->SkyDirection {
            const double x=-std::cos(tilt)*std::sin(angle);
            const double y=std::sin(lat)*std::sin(tilt)+
                std::cos(lat)*std::cos(tilt)*std::cos(angle);
            const double z=-std::cos(lat)*std::sin(tilt)+
                std::sin(lat)*std::cos(tilt)*std::cos(angle);
            return {static_cast<float>(x),static_cast<float>(y),
                static_cast<float>(z)};
        };
        const double solar_ra=right_ascension(solar_longitude);
        s.sidereal_angle=std::remainder(hour+solar_ra,2.*pi);
        s.sun_direction=vector(hour,declination(solar_longitude));
        s.moon_direction=vector(hour+solar_ra-
                                right_ascension(lunar_longitude),
                                declination(lunar_longitude));
        s.sun_elevation_degrees=std::asin(std::clamp(
            double(s.sun_direction.y),-1.,1.))*180./pi;
        s.moon_elevation_degrees=std::asin(std::clamp(
            double(s.moon_direction.y),-1.,1.))*180./pi;
        s.moon_illumination=(1.-std::cos(
            2.*pi*s.settings.moon_phase))*.5;
        s.daylight=std::clamp((double(s.sun_direction.y)+.10)/.27,0.,1.);
        s.daylight=s.daylight*s.daylight*(3.-2.*s.daylight);
        // Approximate local climate: seasonal insolation, diurnal heating,
        // cloud/rain cooling and a 6.5 C/km environmental lapse rate.
        const double season=std::sin(solar_longitude)*std::sin(lat);
        const double snow=std::clamp(s.snow_intensity,0.,1.);
        const double rain=std::clamp(s.rain_intensity,0.,1.);
        const double climate=18.-.17*std::abs(s.settings.latitude_degrees)+
            13.*season+7.*s.daylight-3.*s.settings.cloud_coverage-4.*rain;
        s.air_temperature_celsius=std::clamp(
            climate*(1.-snow)+(-7.+3.*s.daylight)*snow-
                .0065*std::clamp(observer.y,-500.,8500.)+local_atmosphere.temperature_offset_c,-60.,60.);
        s.relative_humidity=std::clamp(.35+.28*s.settings.cloud_coverage+
            .35*std::max(rain,snow)-.08*s.daylight,0.,1.);
        s.relative_humidity+=(local_atmosphere.humidity-s.relative_humidity)*local_atmosphere.influence;
        s.pressure_hpa=atmosphere_pressure(observer.y,local_atmosphere.pressure_offset_hpa);
        s.dew_point_celsius=atmosphere_dew_point(s.air_temperature_celsius,s.relative_humidity);
        s.cloud_offset=std::fmod(wind_distance_,1.);
        // Keep the legacy 0..1 texture phase, but never reset the
        // world-space cloud wind at each wrap (visible whole-sky popping).
        s.flow_phase=wind_distance_;
        s.wind=wind_frame().at(observer.x,observer.y,observer.z);
        s.wind_offset_x_m=wind_offset_x_m_;
        s.wind_offset_z_m=wind_offset_z_m_;
        s.revision=revision_;
        return s;
    }
    static void validate(SkySettings const& s) {
        auto range=[](double v,double lo,double hi,char const* what) {
            if(!std::isfinite(v)||v<lo||v>hi)
                throw std::invalid_argument(what);
        };
        range(s.time_of_day,0,23.999999999,"Sky timeOfDay");
        range(s.day_length_seconds,30,86400,"Sky dayLengthSeconds");
        range(s.latitude_degrees,-90,90,"Sky latitudeDegrees");
        if(s.day_of_year<1||s.day_of_year>365)
            throw std::invalid_argument("Sky dayOfYear must be 1..365");
        range(s.moon_phase,0,1,"Sky moonPhase");
        range(s.cloud_coverage,0,1,"Sky cloudCoverage");
        range(s.cloud_speed,0,1,"Sky cloudSpeed");
        range(s.wind_heading_degrees,-360.,360.,"Sky windHeadingDegrees");
        range(s.wind_gustiness,0,1,"Sky windGustiness");
        range(s.haze,0,1,"Sky haze");
        range(s.fog_density,0,.25,"Sky fogDensity");
        range(s.sun_intensity,0,8,"Sky sunIntensity");
        range(s.moon_intensity,0,4,"Sky moonIntensity");
        range(s.star_density,0,1,"Sky starDensity");
        if(s.preset.size()>96 || s.preset.rfind("sky-",0)!=0 ||
           s.preset.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=
               std::string::npos)
            throw std::invalid_argument("Sky preset must be a safe sky-* identifier");
    }

    // Stable equirectangular RGBA8 sky texture. This is a CPU reference
    // renderer for all providers and can later be swapped for shader LUTs
    // without changing the public API. The optional native YTD texture is
    // preserved as cloud-scale modulation rather than discarded.
    // GPU upload occurs only when the sky source/preset changes. Unlike
    // render_rgba(), this texture contains cloud fields rather than the final
    // coloured sky: R=projection, G=breakup, B/A=flow vector.
    // An authored cloud map is retained instead of being mistaken for a
    // blue sky photograph in the GPU atmospheric shader.
    static std::vector<std::uint8_t> render_gpu_cloud_rgba(
        std::uint32_t width,std::uint32_t height,
        SkyTextureLayers const* layers=nullptr) {
        if(width<16||height<8||width>2048||height>1024)
            throw std::invalid_argument("GPU Sky cloud atlas dimensions invalid");
        const bool authored=layers && layers->valid();
        auto fract=[](double x){return x-std::floor(x);};
        auto hash=[](int x,int y)->double {
            std::uint32_t h=std::uint32_t(x)*0x9e3779b9u+
                std::uint32_t(y)*0x85ebca6bu+0x3198afe5u;
            h^=h>>16;h*=0x7feb352du;h^=h>>15;
            h*=0x846ca68bu;h^=h>>16;
            return double(h&65535u)/65535.;
        };
        auto tile_noise=[&](double u,double v,int period,double vscale) {
            double x=fract(u)*period;
            const double y=std::clamp(v,0.,1.)*vscale;
            int x0=int(std::floor(x))%period;
            const int x1=(x0+1)%period;
            const int y0=int(std::floor(y)),y1=y0+1;
            const double tx=x-std::floor(x),ty=y-y0;
            const double sx=tx*tx*(3.-2.*tx),sy=ty*ty*(3.-2.*ty);
            return (hash(x0,y0)*(1.-sx)+hash(x1,y0)*sx)*(1.-sy)+
                   (hash(x0,y1)*(1.-sx)+hash(x1,y1)*sx)*sy;
        };
        auto sample=[&](SkyLayerImage const& tex,double u,double v,unsigned ch) {
            const double xf=fract(u)*tex.width;
            const double yf=std::clamp(v,0.,1.)*(tex.height-1);
            const auto x0=std::uint32_t(std::floor(xf))%tex.width;
            const auto x1=(x0+1)%tex.width;
            const auto y0=std::uint32_t(std::floor(yf));
            const auto y1=std::min(y0+1,tex.height-1);
            const double tx=xf-std::floor(xf),ty=yf-y0;
            auto pixel=[&](std::uint32_t x,std::uint32_t y) {
                return tex.rgba8[(std::size_t(y)*tex.width+x)*4+ch]/255.;
            };
            return (pixel(x0,y0)*(1.-tx)+pixel(x1,y0)*tx)*(1.-ty)+
                   (pixel(x0,y1)*(1.-tx)+pixel(x1,y1)*tx)*ty;
        };
        std::vector<std::uint8_t> rgba(std::size_t(width)*height*4);
        for(std::uint32_t y=0;y<height;++y)for(std::uint32_t x=0;x<width;++x) {
            const double u=(double(x)+.5)/width;
            const double v=(double(y)+.5)/height;
            // Domain warp is cooked once into the cloud atlas rather than
            // sampled at every GPU volumetric ray-march step. Both offsets
            // repeat in longitude; the sky seam stays periodic.
            const double wu=u+(tile_noise(u+.23,v,5,4)-.5)*.16;
            const double wv=std::clamp(
                v+(tile_noise(u+.47,v,7,5)-.5)*.11,0.,1.);
            const double n0=.56*tile_noise(wu,wv,9,7)+
                .31*tile_noise(wu,wv,21,13)+
                .13*tile_noise(wu,wv,47,31);
            const double n1=.50*tile_noise(wu+.17,wv,17,12)+
                .34*tile_noise(wu+.43,wv,37,24)+
                .16*tile_noise(wu+.07,wv,67,39);
            const double projection=authored?
                .76*sample(layers->cloud_projection,u*2.,v*1.15,0)+.24*n0:n0;
            const double breakup=authored?
                .70*sample(layers->cloud_breakup,u*4.5,v*2.5,0)+.30*n1:n1;
            const double fx=authored?sample(layers->flow_phase,u*2.,v*2.,0):
                tile_noise(u+.12,v,7,6);
            const double fy=authored?sample(layers->flow_phase,u*2.,v*2.,1):
                tile_noise(u+.53,v,7,6);
            const auto offset=(std::size_t(y)*width+x)*4;
            for(unsigned c=0;c<4;++c) {
                // R/G: weather/breakup, B: periodic high-pass dither,
                // A: authored flow Y. No new GPU texture/descriptor needed.
                const double value=c==0?projection:c==1?breakup:c==3?fy:fx;
                rgba[offset+c]=c==2?
                    sky_noise::tile64[(std::size_t(y&63u)*64u)+(x&63u)]:
                    static_cast<std::uint8_t>(
                        std::clamp(value,0.,1.)*255.+.5);
            }
        }
        return rgba;
    }

    std::vector<std::uint8_t> render_rgba(std::uint32_t width,
        std::uint32_t height,const std::uint8_t* native_ytd=nullptr,
        SkyTextureLayers const* layers=nullptr) const {
        if(width<16||height<8||width>2048||height>1024)
            throw std::invalid_argument("Sky RGBA size must fit 16..2048 x 8..1024");
        const auto sky=snapshot();
        constexpr double pi=3.14159265358979323846;
        auto fract=[](double x){return x-std::floor(x);};
        // Provider-neutral source sky layer sampler. All GPU backends receive
        // the same composited equirectangular RGBA8 map from this function.
        auto sample=[](SkyLayerImage const& tex,double u,double v)
            ->std::array<double,3> {
            if(!tex.valid())return {0.,0.,0.};
            u=u-std::floor(u);
            v=std::clamp(v,0.,1.);
            const double xf=u*tex.width;
            const double yf=v*(tex.height-1);
            const auto x0=std::uint32_t(std::floor(xf))%tex.width;
            const auto x1=(x0+1)%tex.width;
            const auto y0=std::uint32_t(std::floor(yf));
            const auto y1=std::min(y0+1,tex.height-1);
            const double fx=xf-std::floor(xf),fy=yf-y0;
            std::array<double,3> c{};
            for(unsigned channel=0;channel<3;++channel) {
                auto px=[&](std::uint32_t x,std::uint32_t y)->double {
                    return tex.rgba8[(std::size_t(y)*tex.width+x)*4+channel]/255.;
                };
                const double top=px(x0,y0)*(1.-fx)+px(x1,y0)*fx;
                const double bottom=px(x0,y1)*(1.-fx)+px(x1,y1)*fx;
                c[channel]=top*(1.-fy)+bottom*fy;
            }
            return c;
        };
        const bool has_layers=layers && layers->valid();
        auto hash=[](int x,int y)->double {
            std::uint32_t h=uint32_t(x)*0x9e3779b9u+
                uint32_t(y)*0x85ebca6bu+0x3198afe5u;
            h^=h>>16;h*=0x7feb352du;h^=h>>15;
            h*=0x846ca68bu;h^=h>>16;
            return double(h&65535u)/65535.;
        };
        auto noise=[&](double x,double y) {
            const int ix=int(std::floor(x)),iy=int(std::floor(y));
            const auto dx=x-ix,dy=y-iy;
            const auto sx=dx*dx*(3-2*dx),sy=dy*dy*(3-2*dy);
            const auto a=hash(ix,iy)*(1-sx)+hash(ix+1,iy)*sx;
            const auto b=hash(ix,iy+1)*(1-sx)+hash(ix+1,iy+1)*sx;
            return a*(1-sy)+b*sy;
        };
        std::vector<std::uint8_t> image(std::size_t(width)*height*4);
        auto dot=[](SkyDirection a,SkyDirection b) {
            return double(a.x)*b.x+double(a.y)*b.y+double(a.z)*b.z;
        };
        const auto latitude=sky.settings.latitude_degrees*pi/180.;
        const auto latitude_sine=std::sin(latitude);
        const auto latitude_cosine=std::cos(latitude);
        for(std::uint32_t y=0;y<height;++y)for(std::uint32_t x=0;x<width;++x) {
            const auto u=(double(x)+.5)/width;
            const auto v=(double(y)+.5)/height;
            auto smooth=[](double lo,double hi,double value) {
                auto t=std::clamp((value-lo)/(hi-lo),0.,1.);
                return t*t*(3.-2.*t);
            };
            // Equirectangular mapping, horizon at v=.5; wrapped azimuth.
            const double longitude=2.*pi*u;
            const double elevation=pi*(v-.5);
            const SkyDirection direction{
                float(std::cos(elevation)*std::sin(longitude)),
                float(std::sin(elevation)),
                float(std::cos(elevation)*std::cos(longitude))};
            const double day=sky.daylight;
            const double horizon=std::pow(1.-std::abs(direction.y),3.);
            const double twilight=std::clamp(1.-std::abs(sky.sun_elevation_degrees)/18.,0.,1.);
            double rgb[3]={
                (1.-day)*(.010+.025*horizon)+day*(.13+.31*horizon),
                (1.-day)*(.013+.020*horizon)+day*(.31+.33*horizon),
                (1.-day)*(.032+.045*horizon)+day*(.62+.24*horizon)
            };
            const double sunset=(1.-day)*twilight*horizon*.58;
            rgb[0]+=sunset;rgb[1]+=sunset*.29;rgb[2]+=sunset*.08;
            const double haze=sky.settings.haze*horizon*(.35+.65*day);
            rgb[0]=rgb[0]*(1.-haze*.42)+.59*haze*.42;
            rgb[1]=rgb[1]*(1.-haze*.42)+.62*haze*.42;
            rgb[2]=rgb[2]*(1.-haze*.42)+.67*haze*.42;
            if(has_layers) {
                // The original PC sky HDR is preserved as BC6H DDS; the
                // compatible YTD version is its tone-mapped source preview.
                // This is a real scene texture, not synthetic cloud noise.
                auto const source=sample(layers->atmosphere,u,v);
                const double blend=.78;
                for(int channel=0;channel<3;++channel)
                    rgb[channel]=rgb[channel]*(1.-blend)+
                        std::pow(source[channel],2.2)*blend;
            }
            const double sun_dot=dot(direction,sky.sun_direction);
            const double moon_dot=dot(direction,sky.moon_direction);
            const double sunglow=sky.settings.sun?std::exp(-45.*(1.-sun_dot))*day*
                sky.settings.sun_intensity:0.;
            rgb[0]+=sunglow*.34;rgb[1]+=sunglow*.22;rgb[2]+=sunglow*.07;
            const bool solar_disc=sky.settings.sun && sun_dot>std::cos(.00465) &&
                sky.sun_direction.y>0.;
            double cloud_opacity=0.;
            // Mirror the GPU lunar terminator in the CPU sky fallback.
            // The visible portion of the moon is lit by the actual sun
            // direction: crescent/quarter/full, not a dimmed full disc.
            if(sky.settings.moon&&sky.moon_illumination>.0001 &&
               moon_dot>.999975 && sky.moon_direction.y>0.) {
                auto cross=[](SkyDirection a,SkyDirection b)->SkyDirection {
                    return {a.y*b.z-a.z*b.y,
                            a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
                };
                auto normalize=[](SkyDirection p)->SkyDirection {
                    const auto len=std::sqrt(
                        double(p.x)*p.x+double(p.y)*p.y+double(p.z)*p.z);
                    return {float(p.x/len),float(p.y/len),float(p.z/len)};
                };
                const auto moon=sky.moon_direction;
                const auto reference=std::abs(moon.y)>.97f?
                    SkyDirection{0.f,0.f,1.f}:SkyDirection{0.f,1.f,0.f};
                const auto right=normalize(cross(reference,moon));
                const auto up=normalize(cross(moon,right));
                const double ux=dot(direction,right)/.00465;
                const double uy=dot(direction,up)/.00465;
                const double radius2=ux*ux+uy*uy;
                if(radius2<1.04) {
                    const double near_side=std::sqrt(std::max(0.,1.-radius2));
                    const auto face=normalize(SkyDirection{
                        float(right.x*ux+up.x*uy-moon.x*near_side),
                        float(right.y*ux+up.y*uy-moon.y*near_side),
                        float(right.z*ux+up.z*uy-moon.z*near_side)});
                    const double lit=smooth(-.045,.075,dot(face,sky.sun_direction));
                    const double edge=1.-smooth(.87,1.04,radius2);
                    const double brightness=sky.settings.moon_intensity*lit*edge;
                    rgb[0]+=.46*brightness;
                    rgb[1]+=.51*brightness;
                    rgb[2]+=.63*brightness;
                }
            }
            if(sky.settings.stars&&sky.sun_direction.y<-.10f&&direction.y>.01f) {
                const double meridian=direction.y*latitude_cosine+
                    direction.z*latitude_sine;
                const double pole=direction.y*latitude_sine-
                    direction.z*latitude_cosine;
                const double right_ascension=sky.sidereal_angle+
                    std::atan2(direction.x,meridian);
                const int sx=int(std::floor(fract(right_ascension/(2.*pi))*1024));
                const int sy=int(std::floor(std::acos(std::clamp(pole,-1.,1.))/pi*512));
                const auto candidate=hash(sx,sy);
                const auto threshold=1.-sky.settings.star_density*.011;
                if(candidate>threshold) {
                    const auto strength=(candidate-threshold)/
                        std::max(.0001,1.-threshold);
                    const auto visibility=(1.-smooth(-.28,-.10,sky.sun_direction.y))*
                        smooth(.01,.16,direction.y);
                    for(int c=0;c<3;++c)rgb[c]+=.75*strength*visibility;
                }
            }
            const double cloud_visibility=smooth(.015,.16,direction.y);
            if(sky.settings.clouds&&sky.settings.cloud_coverage>0.001 &&
               cloud_visibility>0.) {
                // CPU fallback uses the same continuously integrated world
                // wind as the GPU cloud volumes, including its X/Z heading.
                const auto wind_u=sky.wind_offset_x_m*.00025;
                const auto wind_v=sky.wind_offset_z_m*.00025;
                const auto cx=(u+wind_u)*18.;
                const auto cy=(v+wind_v)*10.;
                // Layered CPU sky fallback: broad weather fronts rather than
                // three aligned bands. The main D3D12/Vulkan path ray-marches.
                const auto warp=(noise(cx*.34,cy*.32)-.5)*1.6;
                const auto warped_y=cy+warp*.42;
                auto density=.58*noise(cx+warp,warped_y)+
                    .29*noise(cx*2.2+warp*.65,warped_y*2.2)+
                    .13*noise(cx*4.5,warped_y*4.5);
                if(has_layers) {
                    // Two independent moving cloud layers. The original
                    // g_tNdFetchFlowPhase01Map modulates the UV displacement;
                    // projection and breakup are sampled from authored maps.
                    auto const flow=sample(layers->flow_phase,
                        (u+wind_u)*2.4,(v+wind_v)*2.4);
                    const double du=(flow[0]-.5)*.22;
                    const double dv=(flow[1]-.5)*.14;
                    auto const projected=sample(layers->cloud_projection,
                        (u+wind_u)*2.0+du,
                        (v+wind_v)*1.1+dv);
                    auto const breakup=sample(layers->cloud_breakup,
                        (u+wind_u)*4.5-du*.4,
                        (v+wind_v)*2.7-dv*.5);
                    density=std::clamp(projected[0]*.68+
                        breakup[0]*.22+noise(cx*.8,cy*.8)*.10,0.,1.);
                }
                if(native_ytd) {
                    const auto idx=(std::size_t(y)*width+x)*4;
                    const double source=(double(native_ytd[idx])+
                        native_ytd[idx+1]+native_ytd[idx+2])/765.;
                    density=.8*density+.2*source;
                }
                const auto amount=sky.settings.cloud_coverage;
                const auto deck=smooth(.56,.90,amount)*(1.-.84*sky.convective_clouds);
                const auto threshold=.78-.50*amount-.06*deck;
                const auto coverage=smooth(threshold-.065,threshold+.17,density)*
                    smooth(0.,.15,amount)*cloud_visibility;
                const auto shading=(.12+.78*day)*
                    std::max(.1,sky.settings.sun_intensity);
                cloud_opacity=coverage*(.68+.14*deck);
                for(int c=0;c<3;++c)
                    rgb[c]=rgb[c]*(1.-cloud_opacity)+shading*cloud_opacity;
            }
            if(solar_disc) {
                const double direct=1.-smooth(.35,.67,cloud_opacity);
                constexpr double disk_color[]{1.,.91,.70};
                for(int c=0;c<3;++c)
                    rgb[c]+=(disk_color[c]-rgb[c])*direct;
            }
            // Fill the whole lower hemisphere and converge to the same
            // horizon haze used by the native atmospheric providers.
            const auto sky_visibility=smooth(-.015,.105,direction.y);
            const auto lower=1.-smooth(-.38,-.06,direction.y);
            const auto twilight_glow=sky.settings.sun?
                twilight*std::pow(std::max(0.,sun_dot),6.)*
                (1.-smooth(.04,.32,std::abs(direction.y))):0.;
            constexpr double night_haze[]{.055,.075,.11};
            constexpr double day_haze[]{.23,.315,.395};
            constexpr double warm_scatter[]{.34,.09,.015};
            for(unsigned c=0;c<3;++c) {
                auto const fill=(night_haze[c]+(day_haze[c]-night_haze[c])*day+
                    warm_scatter[c]*twilight_glow)*(1.-.44*lower);
                rgb[c]=fill*(1.-sky_visibility)+rgb[c]*sky_visibility;
            }
            const auto idx=(std::size_t(y)*width+x)*4;
            for(int c=0;c<3;++c)
                image[idx+c]=std::uint8_t(std::clamp(
                    std::pow(std::clamp(rgb[c],0.,1.),1./2.2)*255.,0.,255.));
            image[idx+3]=255;
        }
        return image;
    }
private:
    void advance_step(double delta_seconds) {
        const auto days=delta_seconds/settings_.day_length_seconds;
        const auto hours=settings_.time_of_day+24.*days;
        const auto whole_days=static_cast<int>(std::floor(hours/24.));
        settings_.time_of_day=hours-24.*whole_days;
        // Advance the astronomical season when the simulated date rolls over.
        if(whole_days>0)
            settings_.day_of_year=1+(settings_.day_of_year-1+whole_days)%365;
        elapsed_days_+=days;
        const double previous_seconds=elapsed_seconds_;
        elapsed_seconds_+=delta_seconds;
        timecycle_.advance(delta_seconds);
        const auto previous_weather=weather_.current();
        const auto prior_storm_sequence=weather_.storm_sequence();
        weather_.advance(delta_seconds);
        atmosphere_.advance(delta_seconds);
        lightning_strikes_.erase(std::remove_if(lightning_strikes_.begin(),lightning_strikes_.end(),[this](auto const& strike){
            return elapsed_seconds_-strike.time_seconds>3.;
        }),lightning_strikes_.end());
        auto const field=atmosphere_.frame();
        for(auto const& event:atmosphere_.events()) {
            append_lightning({++next_lightning_id_,{event.x,0.,event.z},
                elapsed_seconds_-(field.age_seconds-event.seconds),
                {event.x,event.cloud_base_m,event.z},false,event.cell_id});
            ++revision_;
        }
        // One world-space strike event per rising atmospheric lightning pulse.
        // Subsequent thunder uses this source ID, position and world timestamp.
        if(!field.active() && weather_.storm_sequence()!=prior_storm_sequence) {
            const auto id=++next_lightning_id_;
            const double angle=std::fmod(double(id)*2.399963229728653,6.283185307179586);
            // The candidate is NOT a ground hit: only Jolt raycasting may
            // resolve its actual Y and make it audible/renderable.
            const double radius=110.+210.*std::abs(std::sin(double(id)*1.61803398875));
            const double x=observer_.x+radius*std::cos(angle);
            const double z=observer_.z+radius*std::sin(angle);
            append_lightning({id,{x,observer_.y,z},elapsed_seconds_,
                {x,observer_.y+2400.,z},false});
            last_auto_lightning_seconds_=elapsed_seconds_;
        }
        // Wind integration is continuous across preset and intensity changes.
        auto const w=weather_.current();
        const double effective_speed=wind_speed(w);
        const double previous_speed=wind_speed(previous_weather);
        // Trapezoidal integration keeps gust/cloud displacement stable
        // across 30/60/120 Hz simulation rates during a weather fade.
        wind_distance_+=.5*delta_seconds*(previous_speed+effective_speed);
        const auto before=SkyWindField::sample(previous_seconds,previous_speed,
            settings_.wind_heading_degrees,settings_.wind_gustiness);
        const auto after=SkyWindField::sample(elapsed_seconds_,effective_speed,
            settings_.wind_heading_degrees,settings_.wind_gustiness);
        wind_offset_x_m_+=.5*delta_seconds*(before.x_mps+after.x_mps);
        wind_offset_z_m_+=.5*delta_seconds*(before.z_mps+after.z_mps);
    }
    void append_lightning(SkyLightningStrike strike) {
        lightning_strikes_.push_back(strike);
        lightning_strike_=strike;
    }
    double wind_speed(SkyWeatherBlend const& weather) const noexcept {
        return settings_.cloud_speed+
            (weather.values.wind_speed-settings_.cloud_speed)*weather.weight;
    }
    SkyWindFrame wind_frame(double speed) const noexcept {
        return {elapsed_seconds_,settings_.enabled?speed:0.,
            settings_.wind_heading_degrees,settings_.wind_gustiness,
            settings_.enabled?wind_sources_:nullptr,
            settings_.enabled?atmosphere_.frame():SkyAtmosphereFrame{}};
    }
    SkySettings settings_{};
    SkyWeatherDirector weather_{};
    SkyAtmosphere atmosphere_{};
    double elapsed_days_=0;
    double elapsed_seconds_=0;
    double wind_distance_=0;
    double wind_offset_x_m_=0,wind_offset_z_m_=0;
    SkyTimeCycle timecycle_{};
    SkyEnvironmentVolumes volumes_{};
    SkyCloudProfile cloud_profile_{};
    std::shared_ptr<std::vector<SkyWindSource> const> wind_sources_;
    SkyWorldPoint observer_{};
    SkyLightningStrike lightning_strike_{};
    std::vector<SkyLightningStrike> lightning_strikes_;
    std::uint64_t next_lightning_id_=0;
    double last_auto_lightning_seconds_=-1000.;
    std::uint64_t revision_=0;
};
} // namespace northstarcpp
