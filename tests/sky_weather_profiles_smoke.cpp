#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_project_config.hpp>
#include <northstarcpp/render_sky_api.h>
#include "../engine/northstarcpp/modules/render/shared/weather/weather_particle_frame.hpp"
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace northstarcpp;
static void check(bool ok,const char* what) {
    if(!ok)throw std::runtime_error(what);
}
static bool near(double a,double b,double tol=1e-8) {
    return std::abs(a-b)<tol;
}
int main() {
    try {
        SkyWeatherDirector weather;
        check(!weather.active(),"Weather director must be opt-in");
        weather.set("rain",2.);
        check(near(weather.current().weight,0.),"Fade must start smoothly");
        weather.advance(1.);
        auto half=weather.current();
        check(near(half.weight,.5) && half.values.rain>.0,
              "Rain fade did not interpolate");
        weather.set("storm",3.);
        check(near(weather.current().weight,half.weight) &&
              near(weather.current().values.rain,half.values.rain),
              "Retargeting weather jumped to a different cloud profile");
        weather.advance(3.);
        check(near(weather.current().weight,1.) &&
              near(weather.current().values.rain,1.) &&
              near(weather.current().values.convective_clouds,1.),
              "Storm did not reach target state");
        bool lightning=false;
        for(int i=0;i<40;++i) {
            weather.advance(.25);
            lightning|=weather.storm_sequence()>0;
        }
        check(lightning,"Storm lightning flash envelope never activates");
        weather.clear(2.);
        weather.advance(2.);
        check(!weather.active()&&near(weather.current().weight,0.),
              "Weather clearing retained rain");
        bool rejected=false;
        try {weather.set("storm;drop-assets",1.);}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Unknown weather preset accepted");
        SkyWeatherDirector source_weather;
        source_weather.configure_authored_profiles({
            {"rpf9/rain",{.9,6.75/220.,0.,0.,.1,.6,0.,0.}},
            {"rpf9/hurricane",{1.,29./220.,0.,0.,0.,.8,0.,1.}}});
        check(source_weather.authored_profile_count()==2,"External catalog registration failed");
        source_weather.set("rpf9/rain");
        check(near(source_weather.current().values.rain,.6),"Imported rain value changed");
        source_weather.set("rpf9/hurricane");
        check(near(source_weather.current().values.wind_speed,29./220.),"Imported hurricane wind changed");
        source_weather.reset();
        check(source_weather.authored_profile_count()==0,"External weather leaked across scene reset");

        SkySettings settings{};settings.enabled=true;
        settings.cloud_speed=.012;settings.cloud_coverage=.32;
        SkyEnvironment fade{settings};
        fade.set_weather_preset("rain",2.);
        double previous_coverage=settings.cloud_coverage;
        for(int i=0;i<20;++i) {
            fade.advance(.1);
            const auto coverage=fade.snapshot().settings.cloud_coverage;
            check(coverage>previous_coverage,"Rain fade initially cleared the sky");
            previous_coverage=coverage;
        }
        check(near(previous_coverage,.92),"Rain fade missed the requested cloud coverage");
        fade.clear_weather_preset(2.);
        fade.advance(1.);
        check(near(fade.snapshot().settings.cloud_coverage,(.92+settings.cloud_coverage)*.5),
              "Weather fade-out did not blend coverage back to the scene");
        SkyEnvironment sky{settings};
        sky.set_weather_preset("rain",0.);
        auto initial=sky.snapshot();
        check(near(initial.rain_intensity,.8) &&
              initial.settings.cloud_coverage>.9 &&
              initial.settings.sun_intensity<settings.sun_intensity &&
              initial.convective_clouds>.70,
              "Sky snapshot did not consume rain profile");
        const auto start_phase=initial.flow_phase;
        sky.advance(.25);
        auto previous=sky.snapshot();
        check(previous.flow_phase>start_phase,"Weather wind did not move clouds");
        sky.set_weather_preset("snow",2.);
        check(near(sky.snapshot().rain_intensity,previous.rain_intensity),
              "Rain-to-snow transition abruptly reset precipitation");
        sky.advance(1.);
        const auto middle=sky.snapshot();
        check(middle.rain_intensity>0. && middle.snow_intensity>0.,
              "Rain-to-snow transition must crossfade precipitation");
        sky.advance(1.);
        const auto snowy=sky.snapshot();
        check(near(snowy.rain_intensity,0.) && snowy.snow_intensity>.7,
              "Snow transition did not reach target");

        sky.set_observer({0.,0.,0.});const auto low=sky.snapshot();
        sky.set_observer({0.,1000.,0.});const auto high=sky.snapshot();
        check(near(low.air_temperature_celsius-high.air_temperature_celsius,6.5,1e-6),
              "Height-dependent air temperature must use the lapse rate");
        check(high.relative_humidity>=0. && high.relative_humidity<=1.,
              "Humidity out of range");
        sky.set_observer({0.,0.,0.});
        SkyWeatherDirector charge30,charge120,ordinaryRain;
        charge30.set("storm");charge120.set("storm");ordinaryRain.set("rain");
        for(int i=0;i<1800;++i){charge30.advance(1./30.);ordinaryRain.advance(1./30.);}
        for(int i=0;i<7200;++i)charge120.advance(1./120.);
        check(charge30.storm_sequence()==charge120.storm_sequence()&&charge30.storm_sequence()>3,
              "Storm sequence depends on simulation frame rate");
        check(ordinaryRain.storm_sequence()<=1,"Ordinary rain became a continuous thunderstorm");
        const auto before_speed=snowy.flow_phase;
        sky.set_weather_preset("storm",0.);
        check(near(sky.snapshot().flow_phase,before_speed),
              "Instant weather changed accumulated cloud coordinates");
        sky.advance(.25);
        check(sky.snapshot().flow_phase>before_speed,
              "New storm wind did not advance");
        settings=sky.settings();settings.paused=true;
        sky.configure(settings);
        const auto paused=sky.snapshot();
        sky.advance(.25);
        check(near(sky.snapshot().flow_phase,paused.flow_phase),
              "Paused weather advanced");

        // Shared, deterministic world wind: heading, gusts and spatial variation.
        auto north=SkyWindField::sample(0.,.025,0.,0.);
        auto east=SkyWindField::sample(0.,.025,90.,0.);
        check(near(north.x_mps,0.) && near(north.z_mps,5.5) &&
              near(east.x_mps,5.5) && near(east.z_mps,0.),
              "World wind direction or UV-to-metres conversion incorrect");
        auto calm=SkyWindField::sample(2.,0.,70.,1.);
        check(near(calm.speed_mps,0.) && near(calm.x_mps,0.),
              "Calm weather introduced wind");
        const auto gust_a=SkyWindField::sample(12.,.05,40.,.85,100.,200.);
        const auto gust_b=SkyWindField::sample(12.,.05,40.,.85,100.,200.);
        const auto gust_near=SkyWindField::sample(12.,.05,40.,.85,101.,200.);
        const auto gust_far=SkyWindField::sample(12.,.05,40.,.85,20000.,200.);
        check(near(gust_a.x_mps,gust_b.x_mps) &&
              near(gust_a.z_mps,gust_b.z_mps) &&
              std::abs(gust_a.speed_mps-gust_near.speed_mps)<.1 &&
              std::abs(gust_a.speed_mps-gust_far.speed_mps)>.001,
              "Spatial gust field is nondeterministic or discontinuous");
        const auto fixed_wind=paused.wind;
        check(std::isfinite(fixed_wind.speed_mps) &&
              fixed_wind.speed_mps>=0.,
              "Weather snapshot has no usable wind sample");
        check(near(sky.snapshot().wind_offset_x_m,paused.wind_offset_x_m) &&
              near(sky.snapshot().wind_offset_z_m,paused.wind_offset_z_m),
              "Paused world wind displacement changed");
        bool bad_wind_rejected=false;
        auto invalid_settings=sky.settings();
        invalid_settings.wind_gustiness=2.;
        try {sky.configure(invalid_settings);}
        catch(std::invalid_argument const&) {bad_wind_rejected=true;}
        check(bad_wind_rejected,"Sky accepted invalid wind gustiness");

        // Frame-rate independence of advection during nonlinear weather fades.
        SkySettings integration_settings{};
        integration_settings.enabled=true;
        integration_settings.wind_heading_degrees=75.;
        integration_settings.wind_gustiness=.65;
        SkyEnvironment at30(integration_settings),at120(integration_settings);
        at30.set_weather_preset("storm",5.);
        at120.set_weather_preset("storm",5.);
        for(int i=0;i<300;++i)at30.advance(1./30.);
        for(int i=0;i<1200;++i)at120.advance(1./120.);
        const auto wind30=at30.snapshot();
        const auto wind120=at120.snapshot();
        check(std::abs(wind30.flow_phase-wind120.flow_phase)<.0005 &&
              std::abs(wind30.wind_offset_x_m-wind120.wind_offset_x_m)<.12 &&
              std::abs(wind30.wind_offset_z_m-wind120.wind_offset_z_m)<.12,
              "Wind displacement differs excessively across frame rates");

        // ABI v2 GPU wind tail must remain float4 and aligned with Vulkan.
        check(NORTHSTARCPP_RENDER_SKY_ABI==4u &&
              sizeof(NorthStarGpuSkyUniforms)==12432u,
              "GPU sky wind ABI mismatch");
        render::particles::GpuFrame particle_frame{};
        particle_frame.time_wind[1]=35.f;
        auto active_wind=at120.snapshot();
        render::apply_weather_particle_frame(particle_frame,active_wind,.016f);
        check(near(particle_frame.time_wind[2],active_wind.wind.x_mps,1e-5) &&
              near(particle_frame.time_wind[3],active_wind.wind.z_mps,1e-5) &&
              near(particle_frame.time_wind[1],35.),
              "GPU particle weather bridge dropped world wind or frame clock");
        auto paused_wind=active_wind;
        paused_wind.settings.paused=true;
        render::apply_weather_particle_frame(particle_frame,paused_wind,.016f);
        check(near(particle_frame.time_wind[0],0.),
              "Paused scene continues GPU weather particle simulation");
        bool bad_frame=false;
        try{render::apply_weather_particle_frame(particle_frame,active_wind,-.1f);}
        catch(std::invalid_argument const&){bad_frame=true;}
        check(bad_frame,"Invalid weather GPU frame delta was accepted");

        const auto project=project_sky::parse(
            R"json({"sky":{"mode":"procedural","weatherPreset":"storm",
            "weatherTransitionSeconds":12,"windHeadingDegrees":105,
            "windGustiness":0.65}})json");
        check(project.weather_preset=="storm" &&
              near(project.weather_transition_seconds,12.) &&
              near(project.settings.wind_heading_degrees,105.) &&
              near(project.settings.wind_gustiness,.65),
              "Project weather profile or wind settings parsing failed");
        rejected=false;
        try{(void)project_sky::parse(
            R"json({"sky":{"mode":"procedural","weatherPreset":"../../evil"}})json");}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Invalid project weather reference accepted");
        std::puts("PASS NorthStar Sky Weather: profiles, rain/snow, transitions, lightning, wind, pause, project");
        return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"FAIL Sky Weather: %s\n",e.what());
        return 1;
    }
}
