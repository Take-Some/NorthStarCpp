// Bounded local fog zones use SkyEnvironmentVolumes, not a second VFX clock.
#include <northstarcpp/sky_timecycle_profile.hpp>
#include <northstarcpp/sky_environment_volumes.hpp>
#include <cmath>
#include <fstream>
#include <iterator>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp;
static void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
int main(){
try{
 const auto xml=R"xml(<timecycle version="1">
  <volume id="metro_fog" kind="fog" shape="sphere"
          x="10" y="3" z="5" radius="8" fade="2"
          priority="12" fogDensity="0.17" />
  <volume id="metro_mist" kind="fog" shape="box"
          x="30" y="2" z="5" hx="5" hy="3" hz="5"
          fade="2" priority="9" fogDensity="0.08" />
 </timecycle>)xml";
 std::ifstream asset("engine/northstarcpp/resources/sharedAssets/timecycles/local_fog_demo.xml");
 check(bool(asset),"SharedAssets local fog XML file missing");
 std::string asset_xml((std::istreambuf_iterator<char>(asset)),{});
 auto actual_asset=timecycle_profile::parse(asset_xml);
 check(actual_asset.volumes.size()==2&&
       actual_asset.volumes[0].kind==SkyVolumeKind::Fog,
       "SharedAssets fog profile is not a valid authored VFS resource");
 auto profile=timecycle_profile::parse(xml);
 check(profile.volumes.size()==2,"Fog XML lost a volume");
 SkyEnvironmentVolumes zones;
 zones.configure(profile.volumes);
 SkyTimeCycleValues world{1.2,.2,.55,.01,.17,.44};
 const auto center=zones.sample({10,3,5},world);
 check(std::abs(center.values.fog_density-.17)<1.e-8,
       "Fog density not sampled at center");
 check(std::abs(center.values.sun_intensity-world.sun_intensity)<1.e-8 &&
       std::abs(center.values.cloud_coverage-world.cloud_coverage)<1.e-8 &&
       std::abs(center.values.haze-world.haze)<1.e-8,
       "Fog overwrote TimeCycle");
 const auto outer=zones.sample({100,3,5},world);
 check(std::abs(outer.values.fog_density-world.fog_density)<1.e-8,
       "Fog density leaked outside volume");
 const auto edge=zones.sample({18,3,5},world);
 check(edge.values.fog_density>.01&&edge.values.fog_density<.17,
       "Fog volume edge has no feather transition");
 check(zones.kind_weights({10,3,5}).fog>.99,
       "Fog feedback channel missing");
 bool rejected=false;
 try{auto bad=profile.volumes;bad[0].values.fog_density=4.;
     zones.configure(bad);}
 catch(std::invalid_argument const&){rejected=true;}
 check(rejected&&zones.size()==2,"Invalid fog asset replaced world zones");
 std::puts("PASS NorthStar localized fog XML / edge / sky isolation");
 return 0;
}catch(std::exception const& e){
 std::fprintf(stderr,"FAIL localized fog: %s\n",e.what());return 1;
}
}
