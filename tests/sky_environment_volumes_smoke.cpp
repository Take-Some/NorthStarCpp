#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_environment_feedback.hpp>
#include <northstarcpp/sky_timecycle_profile.hpp>
#include <northstarcpp/sky_project_config.hpp>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>

using namespace northstarcpp;
static void check(bool pass,char const* message) {
    if(!pass)throw std::runtime_error(message);
}
static SkyTimeCycleValues gray(double fog) {
    return {.sun_intensity=1.,.moon_intensity=.25,
      .cloud_coverage=.5,.fog_density=fog,.haze=.2,.star_density=.5};
}
int main() {
    try {
        SkyEnvironmentVolumes regions;
        auto exterior=regions.sample({0,0,0},gray(.02));
        check(exterior.active_count==0,"Empty volumes changed the sky");
        SkyEnvironmentVolume room;
        room.id="nightclub";room.kind=SkyVolumeKind::Interior;
        room.shape=SkyVolumeShape::Box;room.center={0,0,0};
        room.half_extents={10,5,10};room.fade_distance=2.;
        room.priority=20;room.values=gray(.12);
        SkyEnvironmentVolume weather=room;
        weather.id="rain";weather.kind=SkyVolumeKind::Weather;
        weather.shape=SkyVolumeShape::Sphere;
        weather.center={0,0,0};weather.radius=50.;
        weather.priority=1;weather.values=gray(.08);
        SkyEnvironmentVolume water=room;
        water.id="water";water.kind=SkyVolumeKind::Underwater;
        water.priority=40;water.values=gray(.21);
        water.enabled=false;
        regions.configure({room,weather,water});
        check(regions.size()==3,"Environment volume count");
        auto const at_origin=regions.sample({0,0,0},gray(.02));
        check(at_origin.active_count==2,"Interior and weather should be active");
        check(at_origin.top_priority==20,"Interior should override weather priority");
        check(std::abs(at_origin.values.fog_density-.12)<1e-8,
              "Full interior override must win");
        auto const exterior_only=regions.sample({75,0,0},gray(.02));
        check(exterior_only.active_count==0,"Outside volume must have zero weight");
        check(std::abs(exterior_only.values.fog_density-.02)<1e-8,
              "Outside atmosphere must be unchanged");
        auto const edge=regions.sample({10,0,0},gray(.02));
        check(edge.top_weight>0.0 && edge.top_weight<1.0,
              "Volume must feather across its boundary");
        // Equal priority: order independent, weights combine before layering.
        SkyEnvironmentVolume second=room;
        second.id="blue";second.values=gray(.20);
        regions.configure({second,room});
        auto a=regions.sample({0,0,0},gray(.02));
        regions.configure({room,second});
        auto b=regions.sample({0,0,0},gray(.02));
        check(std::abs(a.values.fog_density-.16)<1e-8 &&
              std::abs(a.values.fog_density-b.values.fog_density)<1e-12,
              "Equal priority overlapping volumes must blend deterministically");
        check(regions.size()==2,"Volume table was not replaced");
        bool rejected=false;
        try {regions.configure({room,room});}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected && regions.size()==2,
              "Invalid profile must preserve last valid volume table");
        auto precipitation=weather;
        precipitation.precipitation=SkyPrecipitation::Rain;
        precipitation.precipitation_intensity=.75;
        regions.configure({precipitation});
        check(std::abs(regions.precipitation_at({0,0,0}).rain-.75)<1e-8,
              "Rain zone must resolve a real precipitation intensity");
        check(regions.precipitation_at({100,0,0}).rain==0.,
              "Rain must stop outside its authored weather zone");
        auto fog_zone=room;
        fog_zone.id="fog_warehouse";
        fog_zone.kind=SkyVolumeKind::Fog;
        fog_zone.priority=30;
        fog_zone.values=gray(.19);
        regions.configure({fog_zone});
        const auto base=gray(.02);
        const auto fog_sample=regions.sample({0,0,0},base);
        check(std::abs(fog_sample.values.fog_density-.19)<1e-8,
              "Local fog failed to set density");
        check(std::abs(fog_sample.values.sun_intensity-
                       base.sun_intensity)<1e-8 &&
              std::abs(fog_sample.values.cloud_coverage-
                       base.cloud_coverage)<1e-8,
              "Fog volume overwrote unrelated atmosphere channels");
        check(regions.kind_weights({0,0,0}).fog>.99,
              "Fog kind feedback absent");
        check(std::abs(regions.sample({40,0,0},base)
              .values.fog_density-.02)<1e-8,
              "Local fog leaks outside its bounds");
        rejected=false;
        try {
            auto invalid=room;
            invalid.precipitation=SkyPrecipitation::Rain;
            regions.configure({invalid});
        }catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"An interior cannot own precipitation emitters");
        const auto fog_xml=R"xml(<timecycle version="1">
          <volume id="fog_tunnel" kind="fog" shape="sphere"
                  x="4" y="3" z="2" radius="12" fade="3"
                  priority="40" fogDensity="0.17" />
        </timecycle>)xml";
        auto const fog_profile=timecycle_profile::parse(fog_xml);
        check(fog_profile.volumes.size()==1 &&
              fog_profile.volumes[0].kind==SkyVolumeKind::Fog,
              "Fog XML asset parsing failed");
        regions.configure(fog_profile.volumes);
        check(std::abs(regions.sample({4,3,2},base)
              .values.fog_density-.17)<1e-8,
              "Authored fog density not applied");
        SkySettings settings;settings.enabled=true;
        SkyEnvironment env{settings};
        env.configure_volumes({room,weather});
        env.set_observer({0,0,0});
        check(std::abs(env.snapshot().settings.fog_density-.12)<1e-8,
              "Sky snapshot must consume observer volumes");
        check(env.snapshot().active_volume_count==2,
              "Sky snapshot must expose diagnostics");
        env.set_observer({75,0,0});
        check(std::abs(env.snapshot().settings.fog_density)<1e-8,
              "Observer movement must update environment");
        auto const revision=env.snapshot().revision;
        env.set_observer({75,0,0});
        check(revision==env.snapshot().revision,
              "Unchanged observer position must not update revision");
        auto const xml=R"xml(<?xml version="1.0"?>
<timecycle version="1">
  <key hour="0" sunIntensity="0.1" moonIntensity="0.7" cloudCoverage="0.5"
       fogDensity="0.05" haze="0.2" starDensity="0.9" />
  <key hour="12" sunIntensity="2" moonIntensity="0.1" cloudCoverage="0.1"
       fogDensity="0.01" haze="0.1" starDensity="0.05" />
  <volume id="room_A" kind="interior" shape="box" x="4" y="2" z="1"
          hx="5" hy="4" hz="6" fade="2" priority="10" strength="1"
          sunIntensity="0.2" moonIntensity="0.4" cloudCoverage="0.2"
          fogDensity="0.07" haze="0.5" starDensity="0.1" />
</timecycle>)xml";
        const auto project=project_sky::parse(R"json(
            {"sky":{"mode":"procedural",
                    "timeCycleProfile":"timecycles/urban_weather.xml"}})json");
        check(project.timecycle_profile=="timecycles/urban_weather.xml",
              "Scene sky must accept safe TimeCycle VFS reference");
        rejected=false;
        try {(void)project_sky::parse(R"json(
            {"sky":{"mode":"procedural",
                    "timeCycleProfile":"../../private/secret.xml"}})json");}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"TimeCycle VFS path traversal must be rejected");
        auto profile=timecycle_profile::parse(xml);
        check(profile.keys.size()==2 && profile.volumes.size()==1,
              "XML profile must parse keyframes and volumes");
        env.configure_timecycle(std::move(profile.keys));
        env.configure_volumes(std::move(profile.volumes));
        env.set_time(12);
        env.set_observer({4,2,1});
        check(env.snapshot().top_volume_priority==10,
              "Scene XML volume priority was lost");
        rejected=false;
        try {timecycle_profile::parse(
            "<!DOCTYPE doc [<!ENTITY test 'bad'>]><timecycle version='1'/>");}
        catch(std::exception const&) {rejected=true;}
        check(rejected,"DTD/ENTITY must not be accepted");
        // KaylaNightCity: validate actual authored scene-profile binding and
        // real local Highway 101 road coordinates, not guessed district bounds.
        std::ifstream scene_doc("../Projects/KaylaNightCity/main.nscn.sky.json");
        check(scene_doc.good(),"KaylaNightCity sky profile is missing");
        std::string scene_json((std::istreambuf_iterator<char>(scene_doc)),
                               std::istreambuf_iterator<char>());
        auto const night_sky=project_sky::parse(scene_json);
        check(night_sky.timecycle_profile=="timecycles/highway101_prologue.xml",
              "Night City did not link its authored Highway 101 TimeCycle");
        std::ifstream authored(
            "../Projects/KaylaNightCity/assets/timecycles/highway101_prologue.xml");
        check(authored.good(),"Night City timecycle XML asset is missing");
        std::string authored_xml((std::istreambuf_iterator<char>(authored)),
                                 std::istreambuf_iterator<char>());
        auto const highway=timecycle_profile::parse(authored_xml);
        check(highway.keys.size()==4 && highway.volumes.size()==2,
              "Expected Night City highway profile with two local regions");
        SkyEnvironment highway_sky{night_sky.settings};
        highway_sky.configure_timecycle(highway.keys);
        highway_sky.configure_volumes(highway.volumes);
        highway_sky.set_observer({845,31,2277});
        check(highway_sky.snapshot().active_volume_count>0,
              "Road north environment volume must cover authored road cells");
        highway_sky.set_observer({845,31,2190});
        check(highway_sky.snapshot().active_volume_count>0,
              "Road south environment volume must cover authored road cells");
        check(highway_sky.volumes().precipitation_at({845,31,2277}).rain>.5,
              "Highway 101 north rainfall was not loaded from XML");
        check(highway_sky.volumes().precipitation_at({845,31,2190}).rain==0.,
              "Southern fog zone must not accidentally produce rain");
        highway_sky.set_observer({0,0,0});
        check(highway_sky.snapshot().active_volume_count==0,
              "Highway regions must not change remote Night City coordinates");
        SkyEnvironmentVolume submerged=room;
        submerged.id="test_water";submerged.kind=SkyVolumeKind::Underwater;
        submerged.priority=55;
        submerged.strength=1.0;
        env.clear_volumes();
        env.configure_volumes({submerged,weather});
        env.set_observer({0,0,0});
        auto kind=env.volumes().kind_weights(env.observer());
        check(kind.underwater>0.99 && kind.weather>0.99,
              "Independent weather/underwater feedback channels lost");
        SkyEnvironmentFeedback feedback;
        auto const held_time=env.snapshot().settings.time_of_day;
        for(int frame=0;frame<60;++frame)feedback.advance(env,1.0/60.0);
        check(feedback.state().underwater_active &&
              feedback.state().underwater>0.95,
              "Submerged PostFX state failed to enter water");
        env.set_observer({90,0,0});
        for(int frame=0;frame<60;++frame)feedback.advance(env,1.0/60.0);
        check(!feedback.state().underwater_active &&
              feedback.state().underwater<0.03,
              "Underwater state failed to fade out with hysteresis");
        check(env.snapshot().settings.time_of_day==held_time,
              "Environment feedback illegally advances world time");
        env.reset();
        check(env.volumes().size()==0 && env.timecycle().key_count()==0,
              "World reset must remove profile state");
        std::puts("PASS engine.timecycle volumes: XML, priorities, edge blending, reset");
        return 0;
    } catch(std::exception const& e) {
        std::fprintf(stderr,"FAIL engine.timecycle volumes: %s\n",e.what());
        return 1;
    }
}
