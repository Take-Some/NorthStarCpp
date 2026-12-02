#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_wind_events.hpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <stdexcept>

using namespace northstarcpp;
static void check(bool okay,const char* what) {
    if(!okay)throw std::runtime_error(what);
}
int main() {
    try {
        {
            SkyTimeCycle cycle;
            SkyTimeCycleValues base{}, bright{}, mist{};
            base.sun_intensity=0.;
            bright.sun_intensity=2.;
            mist.sun_intensity=1.;
            mist.fog_density=.2;
            cycle.configure({{12.,base}});
            cycle.set_modifier(bright,2.);
            cycle.advance(1.);
            cycle.set_modifier(mist,2.);
            auto sample=cycle.evaluate(12.,base);
            check(std::abs(sample.sun_intensity-1.)<1.e-12 && sample.fog_density==0.,
                  "Retargeting a partial timecycle fade jumped at its start");
            cycle.advance(1.);
            sample=cycle.evaluate(12.,base);
            check(std::abs(sample.sun_intensity-1.)<1.e-12 &&
                  std::abs(sample.fog_density-.1)<1.e-12,
                  "Crossfade introduced a lighting pulse between equal sun intensities");
            cycle.clear_modifier(2.);
            cycle.advance(1.);
            sample=cycle.evaluate(12.,base);
            check(std::abs(sample.sun_intensity-.5)<1.e-12 &&
                  std::abs(sample.fog_density-.05)<1.e-12,
                  "Interrupted timecycle clear lost the current mixed lighting");
            cycle.advance(1.);
            check(!cycle.has_modifier() && cycle.evaluate(12.,base).fog_density==0.,
                  "Completed fade did not restore the authored curve");
        }
        SkyEnvironment sky;
        check(!sky.settings().enabled,"Legacy sky must remain unchanged before opt-in");
        SkySettings settings{};
        settings.enabled=true;
        settings.latitude_degrees=0;
        settings.day_of_year=81; // Equinox at equator.
        settings.time_of_day=12;
        settings.cloud_coverage=.37;
        settings.fog_density=.045;
        check(settings.fog_density>.0,"Authored fog is enabled");
        settings.day_length_seconds=1200;
        settings.moon_phase=.5;
        sky.configure(settings);
        const auto noon=sky.snapshot();
        check(noon.sun_direction.y>.98f,"Equinox noon sun should be high");
        check(noon.daylight>.95,"Noon daylight should be bright");
        check(std::abs(noon.settings.fog_density-.045)<1e-9,
              "Sky fogDensity must persist in a provider-neutral snapshot");
        sky.set_time(0);
        const auto midnight=sky.snapshot();
        check(midnight.sun_direction.y<-.98f,"Midnight sun must be below horizon");
        check(midnight.moon_direction.y>.98f,"Full moon should rise at midnight");
        check(midnight.daylight<.05,"Night must have low daylight");
        for(int date:{81,365}) {
            auto rollover_config=settings;
            rollover_config.day_of_year=date;
            rollover_config.time_of_day=23.9998;
            SkyEnvironment calendar{rollover_config};
            const auto previous=calendar.snapshot();
            calendar.advance(.1);
            const auto current=calendar.snapshot();
            check(current.settings.day_of_year==1+date%365,"Calendar failed to advance");
            const auto rotation=std::remainder(current.sidereal_angle-
                previous.sidereal_angle,6.283185307179586);
            check(std::abs(rotation)<.001,"Sidereal angle jumped at the date change");
            check(std::abs(current.moon_direction.z-previous.moon_direction.z)<.001f,
                  "Lunar direction jumped at the date change");
        }
        auto starry=sky.render_rgba(256,128);
        check(starry.size()==256u*128u*4u,"Night texture byte size");
        for(std::size_t i=3;i<starry.size();i+=4)
            check(starry[i]==255,"Sky alpha should be opaque");
        sky.set_time(12);
        const auto day=sky.render_rgba(256,128);
        check(day!=starry,"Sky texture must change across day and night");
        const auto before=sky.snapshot();
        sky.advance(.5);
        check(sky.snapshot().settings.time_of_day>before.settings.time_of_day,
              "Clock should advance from game dt");
        sky.configure(SkySettings{.enabled=true,.paused=true});
        const auto paused=sky.snapshot().settings.time_of_day;
        sky.advance(.5);
        check(sky.snapshot().settings.time_of_day==paused,"Paused sky clock must stop");
        bool rejected=false;
        try {SkySettings invalid;invalid.time_of_day=24;sky.configure(invalid);}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Invalid hour must be rejected");
        rejected=false;
        try {SkySettings invalid;invalid.cloud_coverage=3;sky.configure(invalid);}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Invalid cloud coverage must be rejected");
        rejected=false;
        try {SkySettings invalid;invalid.fog_density=.5;sky.configure(invalid);}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Invalid sky fog density must be rejected");
        // The same phase must determine the apparent angle from the sun
        // at every season and latitude, including the solstices.
        SkySettings seasonal=settings;
        seasonal.latitude_degrees=34.;
        seasonal.day_of_year=172;
        for (double phase : {0.,.125,.25,.5,.75,.875,1.}) {
            seasonal.moon_phase=phase;
            SkyEnvironment orbit{seasonal};
            auto const snapshot=orbit.snapshot();
            auto const sun=snapshot.sun_direction;
            auto const moon=snapshot.moon_direction;
            const double direction_dot=sun.x*moon.x+sun.y*moon.y+sun.z*moon.z;
            check(std::abs(snapshot.moon_illumination-(1.-direction_dot)*.5)<1.e-6,
                  "Lunar disk orientation did not match the authored phase");
            check(std::abs(snapshot.sun_elevation_degrees-79.44)<.01,
                  "Summer noon sun is at the wrong solar elevation");
        }
        auto quarter=settings;
        quarter.moon_phase=.25;
        SkyEnvironment waxing{quarter};
        waxing.set_time(12.);
        check(waxing.snapshot().moon_direction.x>.9f,
              "Waxing quarter must lie east of the noon sun");
        waxing.set_time(18.);
        check(waxing.snapshot().moon_direction.y>.9f,
              "Waxing quarter must reach the meridian in the evening");
        quarter.moon_phase=.75;
        SkyEnvironment waning{quarter};
        waning.set_time(6.);
        check(waning.snapshot().moon_direction.y>.9f,
              "Waning quarter must reach the meridian in the morning");

        // Provider-neutral authored sky and dual flow-map cloud layers.
        SkySettings textured{};
        textured.enabled=true;
        textured.cloud_coverage=.75;
        textured.cloud_speed=.18; // real-simulation seconds, periodic UV phase
        textured.day_length_seconds=86400;
        sky.configure(textured);
        SkyTextureLayers source{};
        auto paint=[](SkyLayerImage& layer,unsigned seed) {
            layer.width=32;layer.height=16;
            layer.rgba8.resize(32u*16u*4u);
            for(unsigned y=0;y<16;++y)for(unsigned x=0;x<32;++x) {
                auto index=(y*32+x)*4;
                layer.rgba8[index]=std::uint8_t((x*19+y*7+seed)%256);
                layer.rgba8[index+1]=std::uint8_t((x*9+y*31+seed)%256);
                layer.rgba8[index+2]=std::uint8_t((x*37+y*13+seed)%256);
                layer.rgba8[index+3]=255;
            }
        };
        paint(source.atmosphere,21);
        paint(source.cloud_projection,104);
        paint(source.flow_phase,183);
        paint(source.cloud_breakup,67);
        check(source.valid(),"Authored sky source layers should validate");
        auto const plain=sky.render_rgba(128,64);
        auto const layered=sky.render_rgba(128,64,nullptr,&source);
        check(layered!=plain,"Authored sky.ytd/clouds.ytd must change sky pixels");
        auto const offset0=sky.snapshot().flow_phase;
        for(unsigned i=0;i<8;++i)sky.advance(1.);
        auto const offset1=sky.snapshot().flow_phase;
        check(offset1!=offset0,"Cloud flow phase must change with game dt");
        auto const moving=sky.render_rgba(128,64,nullptr,&source);
        check(moving!=layered,"Original cloud flow layers must animate");
        textured.paused=true;sky.configure(textured);
        auto const paused_phase=sky.snapshot().flow_phase;
        sky.advance(.5);
        check(sky.snapshot().flow_phase==paused_phase,
              "Paused world must stop flow-map animation");
        rejected=false;
        try {
            SkySettings invalid;invalid.preset="../bad";
            sky.configure(invalid);
        }catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Path traversal in sky preset must be rejected");
        // GPU cloud advection must remain continuous when the UI-friendly
        // 0..1 texture phase wraps; otherwise all cloud shapes pop in one frame.
        SkySettings wind{};
        wind.enabled=true;
        wind.cloud_speed=1.0;
        SkyEnvironment wrapped{wind};
        wrapped.advance(.75);
        auto const before_wrap=wrapped.snapshot();
        wrapped.advance(.50);
        auto const after_wrap=wrapped.snapshot();
        check(after_wrap.flow_phase>before_wrap.flow_phase &&
              after_wrap.flow_phase>1.0 &&
              after_wrap.cloud_offset<before_wrap.cloud_offset,
              "Sky cloud flow phase jumped backwards at modulo wrap");
        wind.cloud_speed=.2;
        wrapped.configure(wind);
        check(std::abs(wrapped.snapshot().flow_phase-after_wrap.flow_phase)<1.e-9,
              "Changing weather wind speed teleported the cloud field");
        wrapped.advance(.5);
        check(std::abs(wrapped.snapshot().flow_phase-after_wrap.flow_phase-.10)<1.e-9,
              "Cloud flow must integrate the current wind speed");
        // A short weather transition must not lose most of its advection when
        // it completes within a long caller tick. The known smoothstep fade
        // integral anchors this check independently of the integration code.
        for(double gustiness:{0.,.65}) {
            SkySettings changing{};
            changing.enabled=true;
            changing.wind_gustiness=gustiness;
            changing.day_of_year=365;
            changing.day_length_seconds=30.;
            changing.time_of_day=23.99;
            SkyEnvironment coarse{changing},fine{changing},finer{changing};
            auto ticks=[](SkyEnvironment& env,int count,int rate) {
                for(int i=0;i<count;++i)env.advance(1./rate);
            };
            auto same_motion=[](SkySnapshot const& a,SkySnapshot const& b,double tolerance) {
                check(std::abs(a.flow_phase-b.flow_phase)<tolerance &&
                      std::abs(a.wind_offset_x_m-b.wind_offset_x_m)<tolerance &&
                      std::abs(a.wind_offset_z_m-b.wind_offset_z_m)<tolerance,
                      "Cloud advection depends on the caller timestep during weather fades");
                check(std::abs(a.settings.cloud_coverage-b.settings.cloud_coverage)<1.e-10 &&
                      std::abs(a.rain_intensity-b.rain_intensity)<1.e-10,
                      "Weather evolution diverged from the cloud integration clock");
            };
            coarse.set_weather_preset("storm",.1);
            fine.set_weather_preset("storm",.1);
            finer.set_weather_preset("storm",.1);
            coarse.advance(1.);ticks(fine,60,60);ticks(finer,120,120);
            check(std::abs(coarse.snapshot().flow_phase-.05585)<1.e-10,
                  "A short storm fade lost integrated cloud movement after a hitch");
            same_motion(coarse.snapshot(),fine.snapshot(),1.e-9);
            same_motion(coarse.snapshot(),finer.snapshot(),2.e-4);
            check(coarse.settings().day_of_year==1 && fine.settings().day_of_year==1 &&
                  std::abs(coarse.settings().time_of_day-.79)<1.e-10 &&
                  std::abs(coarse.settings().time_of_day-fine.settings().time_of_day)<1.e-10,
                  "Bounded sky integration changed calendar rollover");

            coarse.set_weather_preset("clear",.4);
            fine.set_weather_preset("clear",.4);
            coarse.advance(.1);ticks(fine,6,60);
            const auto retarget_start=coarse.snapshot();
            coarse.set_weather_preset("rain",.05);
            fine.set_weather_preset("rain",.05);
            check(std::abs(coarse.snapshot().settings.cloud_coverage-
                           retarget_start.settings.cloud_coverage)<1.e-10 &&
                  coarse.snapshot().flow_phase==retarget_start.flow_phase,
                  "Retargeting weather teleported the existing cloud state");
            coarse.advance(.5);ticks(fine,30,60);
            same_motion(coarse.snapshot(),fine.snapshot(),1.e-9);
            coarse.clear_weather_preset(.1);fine.clear_weather_preset(.1);
            coarse.advance(.5);ticks(fine,30,60);
            same_motion(coarse.snapshot(),fine.snapshot(),1.e-9);
            check(!coarse.weather().active() && !fine.weather().active(),
                  "A completed weather clear left an active override");
            auto freeze=coarse.settings();freeze.paused=true;coarse.configure(freeze);
            const auto stopped=coarse.snapshot();coarse.advance(1.);
            same_motion(coarse.snapshot(),stopped,1.e-12);
        }
        // Both lightning paths must retain each event once, at the same world
        // time, when one caller tick contains many atmosphere/charge steps.
        for(bool spatial:{false,true}) {
            SkySettings lightning_settings{};lightning_settings.enabled=true;
            SkyEnvironment coarse{lightning_settings},fine{lightning_settings};
            if(spatial) {
                SkyAtmosphereFeature cell{};cell.id=7;
                cell.velocity_x=12.;cell.velocity_z=-4.;
                coarse.configure_atmosphere({cell});fine.configure_atmosphere({cell});
            }else {
                coarse.set_weather_preset("storm");fine.set_weather_preset("storm");
            }
            for(int second=0;second<20;++second) {
                coarse.advance(1.);
                for(int i=0;i<60;++i)fine.advance(1./60.);
                auto const& a=coarse.lightning_strikes();
                auto const& b=fine.lightning_strikes();
                check(a.size()==b.size(),"Sky substeps lost or duplicated lightning events");
                for(std::size_t i=0;i<a.size();++i)
                    check(a[i].id==b[i].id && a[i].storm_cell_id==b[i].storm_cell_id &&
                          std::abs(a[i].time_seconds-b[i].time_seconds)<1.e-10 &&
                          std::abs(a[i].origin.x-b[i].origin.x)<1.e-10 &&
                          std::abs(a[i].origin.z-b[i].origin.z)<1.e-10 &&
                          (i==0 || a[i-1].id<a[i].id),
                          "Sky substeps changed lightning identity, source or timestamp");
            }
            check(coarse.lightning_strike().id>0 &&
                  coarse.lightning_strike().id==fine.lightning_strike().id,
                  "Lightning regression did not produce matching discharges");
        }
        // Spatial sampling shares the weather blend and world clock.
        SkyWorldPoint station{150.,0.,-50.};
        wrapped.set_observer(station);
        wrapped.set_weather_preset("storm",1.);
        wrapped.advance(.25);
        auto const recorded=wrapped.snapshot().wind;
        auto const local=wrapped.wind_at(station);
        check(local.x_mps==recorded.x_mps && local.z_mps==recorded.z_mps,
              "Entity and observer wind disagree during a weather blend");
        check(std::abs(wrapped.wind_at({-1800.,0.,-50.}).x_mps-local.x_mps)>.001,
              "Different map locations must have different gust exposure");
        auto freeze=wrapped.settings();freeze.paused=true;wrapped.configure(freeze);
        wrapped.advance(.5);
        check(wrapped.wind_at(station).x_mps==local.x_mps,
              "Pause failed to freeze world wind");
        SkyWindEvents events;
        check(events.update({},0.).changed,"Initial still air sample was suppressed");
        const SkyWindSample gust{8.,0.,8.,1.2};
        check(!events.update(gust,.05).changed,"Wind event cap failed");
        auto flags=events.update(gust,.2);
        check(flags.changed && flags.gust_changed && flags.gusting,
              "Gust onset did not emit an edge");
        const SkyWindSample hysteresis{8.,0.,8.,1.12};
        flags=events.update(hysteresis,.25);
        check(!flags.changed && !flags.gust_changed && flags.gusting,
              "Wind gust flickered inside hysteresis");
        flags=events.update({},.25);
        check(flags.changed && flags.gust_changed && !flags.gusting,
              "Calm did not terminate the gust event");
        // Native timecycle: sorted cyclic keys, seamless midnight and
        // deterministic fading without a duplicate wall-clock.
        SkyTimeCycleValues dark{.05,.8,.8,.10,.7,.9};
        SkyTimeCycleValues bright{2.0,.05,.05,.005,.05,.05};
        SkySettings calendar{};
        calendar.enabled=true;
        calendar.day_of_year=365;
        calendar.day_length_seconds=30.;
        calendar.time_of_day=23.99;
        SkyEnvironment cycle{calendar};
        cycle.configure_timecycle({{12.,bright},{0.,dark}});
        check(cycle.timecycle().key_count()==2,
              "Timecycle keys must be configured once");
        const auto before_midnight=cycle.snapshot();
        cycle.set_time(.01);
        const auto after_midnight=cycle.snapshot();
        check(std::abs(before_midnight.settings.fog_density-
                       after_midnight.settings.fog_density)<.002,
              "Timecycle interpolation must wrap through midnight");
        cycle.set_time(23.99);
        cycle.advance(1.0);
        check(cycle.settings().day_of_year==1,
              "World clock must advance the simulated calendar at midnight");
        check(cycle.settings().time_of_day>=0.0 &&
              cycle.settings().time_of_day<24.0,
              "World clock must normalize the hour");
        check(std::abs(cycle.snapshot().settings.sun_intensity-dark.sun_intensity)<.03,
              "Native sky snapshot must use timecycle keys");
        SkyTimeCycleValues storm{.1,.05,1.,.22,1.,0.};
        cycle.set_timecycle_modifier(storm,1.0);
        const auto fog_start=cycle.snapshot().settings.fog_density;
        cycle.advance(.5);
        const auto fog_middle=cycle.snapshot().settings.fog_density;
        check(fog_middle>fog_start && fog_middle<storm.fog_density,
              "Timecycle modifier must fade in smoothly");
        cycle.advance(.5);
        check(std::abs(cycle.snapshot().settings.fog_density-storm.fog_density)<1.e-9,
              "Timecycle fade must reach its exact target");
        cycle.clear_timecycle_modifier(1.);
        cycle.advance(1.);
        check(!cycle.timecycle().has_modifier(),
              "Completed modifier fade must release the modifier");
        bool duplicate_rejected=false;
        try {cycle.configure_timecycle({{0.,dark},{0.,bright}});}
        catch(std::invalid_argument const&) {duplicate_rejected=true;}
        check(duplicate_rejected,"Duplicate timecycle keys must be rejected");
        check(cycle.timecycle().key_count()==2,
              "Invalid timecycle must not overwrite the previous curve");
        cycle.reset();
        check(!cycle.timecycle().configured() &&
              !cycle.timecycle().has_modifier(),
              "Reset must clear native timecycle data");
        sky.reset();
        check(!sky.settings().enabled,"Reset must restore original sky rendering");
        std::puts("PASS engine.sky: day/night, sun/moon, texture, pause, validation");
        return 0;
    } catch(std::exception const& error) {
        std::fprintf(stderr,"engine.sky FAIL: %s\n",error.what());
        return 1;
    }
}
