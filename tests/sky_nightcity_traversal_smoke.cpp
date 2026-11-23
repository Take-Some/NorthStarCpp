// NorthStarCpp — authored NEF8 Highway 101 region traversal QA.
// Samples a camera along a real scene-space road; does not assert a real
// player-controlled physics walkthrough. VFX weather particles are simulated.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/sky_project_config.hpp>
#include <northstarcpp/sky_environment_feedback.hpp>
#include <northstarcpp/vfx_domain_systems.hpp>
#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace northstarcpp;
static void must(bool test,char const* message) {
    if(!test)throw std::runtime_error(message);
}
int main() {
 try {
    auto const scene=load_scene("../Projects/KaylaNightCity/main.nscn");
    must(scene.objects.size()>=100,"Night City NEF8 scene too small for road QA");
    AssetStore assets;
    assets.mount_project_assets("../Projects/KaylaNightCity",
        "engine/northstarcpp/resources/sharedAssets");
    auto const authored=project_sky::load(assets,"main.nscn");
    must(authored.timecycle.volumes.size()==2,"Missing authored weather zones");
    SkyEnvironment sky(authored.settings);
    sky.configure_timecycle(authored.timecycle.keys);
    sky.configure_volumes(authored.timecycle.volumes);
    sky.set_time(12);
    const auto invariant_hour=sky.snapshot().settings.time_of_day;
    SkyEnvironmentFeedback feedback;
    vfx::EngineVfxSystem vfx;
    std::filesystem::create_directories("out/qa/timecycle_nightcity");
    std::ofstream output("out/qa/timecycle_nightcity/highway101_traversal.csv",
                         std::ios::trunc);
    must(output.good(),"Cannot write traversal QA CSV");
    output<<"step,x,y,z,fog_density,cloud_coverage,rain,active_volumes,"
             "active_particles,underwater\n";
    // Actual NorthStar local highway ranges 2155-2305 Z; the route enters
    // northern precipitation, traverses the gap and southern haze, then exits.
    const float z0=2330.f,z1=2130.f;
    double maximum_rain=0.,max_south_haze=0.;
    std::size_t rain_frames=0,clear_frames=0,transition_count=0;
    bool previous_inside=false,first=true;
    bool north=false,south=false,outside=false;
    std::size_t maximum_particles=0;
    for(int step=0;step<=600;++step) {
        const float t=float(step)/600.f;
        SkyWorldPoint const pos{845.,31.,double(z0+(z1-z0)*t)};
        sky.set_observer(pos);
        auto const snapshot=sky.snapshot();
        auto const precip=sky.volumes().precipitation_at(pos);
        auto const weights=sky.volumes().kind_weights(pos);
        feedback.advance(sky,1./60.);
        const bool inside=precip.rain>.05;
        if(!first && inside!=previous_inside)++transition_count;
        first=false;previous_inside=inside;
        if(inside)++rain_frames;else ++clear_frames;
        maximum_rain=std::max(maximum_rain,precip.rain);
        if(pos.z>2260. && pos.z<2290.)north=true;
        if(pos.z>2165. && pos.z<2210.) {
            south=true;
            if(precip.rain<.0001)
                max_south_haze=std::max(max_south_haze,
                    snapshot.settings.haze);
        }
        if(pos.z<2140. && snapshot.active_volume_count==0)outside=true;
        const float rain=float(precip.rain*
             (1.-std::max(weights.interior,weights.underwater)));
        if(rain>.005f)
            vfx.precipitation(vfx::WeatherSystem::Type::rain,
                              std::clamp(rain,0.f,1.f));
        else
            vfx.precipitation(vfx::WeatherSystem::Type::clear,0.f);
        vfx.weather_wind(snapshot.wind); // shared world-space gust field
        vfx.advance(1.f/60.f,
            {float(pos.x),float(pos.y),float(pos.z)});
        maximum_particles=std::max(maximum_particles,
                                    vfx.pool().particles().size());
        if(step%5==0)output<<step<<","<<pos.x<<","<<pos.y<<","<<pos.z<<","
           <<snapshot.settings.fog_density<<","
           <<snapshot.settings.cloud_coverage<<","<<precip.rain<<","
           <<snapshot.active_volume_count<<","
           <<vfx.pool().particles().size()<<","
           <<feedback.state().underwater<<"\n";
        must(std::abs(sky.snapshot().settings.time_of_day-invariant_hour)<1e-8,
             "Spatial traversal changed the global world clock");
    }
    must(north&&south&&outside,"Road route does not visit all QA regions");
    must(maximum_rain>.5,"North authored rain never reached target intensity");
    must(rain_frames>30 && clear_frames>30 && transition_count>=2,
         "Rain entry/exit transitions were not observed");
    must(maximum_particles>20,"Real weather VFX particles were not emitted");
    must(max_south_haze>.2,"Southern authored haze not sampled");
    std::printf(
       "PASS Night City Highway 101: %zu objects, entry/exit=%zu, "
       "max_rain=%.3f, particle_peak=%zu, constant_time=%.2f\n",
       scene.objects.size(),transition_count,maximum_rain,
       maximum_particles,invariant_hour);
    return 0;
 } catch(std::exception const& e) {
    std::fprintf(stderr,"FAIL Night City traversal: %s\n",e.what());
    return 1;
 }
}
