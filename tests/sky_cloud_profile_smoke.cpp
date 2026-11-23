// Native authored multi-band cloud profile, using the existing world Sky clock.
#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_project_config.hpp>
#include <fstream>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp;
void check(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
int main(){
try{
 std::ifstream file("engine/northstarcpp/resources/sharedAssets/clouds/urban_storm.xml");
 check(bool(file),"Cloud VFS asset missing");
 std::string xml((std::istreambuf_iterator<char>(file)),{});
 auto profile=SkyCloudProfile::parse(xml);
 check(profile.configured(),"Cloud profile not configured");
 check(profile.layers()[0].enabled&&profile.layers()[1].enabled&&
       profile.layers()[2].enabled,"Cloud band missing");
 const auto coverage=profile.aggregate_coverage();
 check(coverage>.5&&coverage<=1.,"Cloud aggregate coverage outside bounds");
 SkySettings settings;settings.enabled=true;
 SkyEnvironment env{settings};
 auto base=env.snapshot().settings.cloud_coverage;
 env.configure_cloud_profile(profile);
 auto changed=env.snapshot();
 check(changed.cloud_profile_active &&
       changed.settings.cloud_coverage>base,
       "Authored cloud density did not reach SkySnapshot");
 check(changed.cloud_layers[1].wind_x>changed.cloud_layers[0].wind_x,
       "Cloud band winds were collapsed");
 const auto old_revision=changed.revision;
 env.set_weather_preset("storm");
 env.advance(.1);
 check(env.snapshot().convective_clouds>.5 &&
       env.snapshot().revision>=old_revision,
       "Storm cloud layer lost its weather channel");
 bool rejected=false;
 try{SkyCloudProfile::parse("<!DOCTYPE x><cloudProfile version='1'/>");}
 catch(std::exception const&){rejected=true;}
 check(rejected,"Unsafe cloud XML accepted");
 rejected=false;
 try{
   SkyCloudProfile::parse(R"xml(<cloudProfile version="1">
       <layer band="low" bottomKm="1" topKm="3" coverage=".5"/>
       <layer band="low" bottomKm="1" topKm="3" coverage=".5"/>
     </cloudProfile>)xml");
 }catch(std::exception const&){rejected=true;}
 check(rejected,"Duplicate cloud band accepted");
 rejected=false;
 try{(void)project_sky::parse(R"json(
     {"sky":{"mode":"procedural","cloudProfile":"../../unsafe.xml"}})json");}
 catch(std::exception const&){rejected=true;}
 check(rejected,"Unsafe cloud VFS path accepted");
 auto const conf=project_sky::parse(R"json(
    {"sky":{"mode":"procedural","cloudProfile":"clouds/urban_storm.xml"}})json");
 check(conf.cloud_profile_reference=="clouds/urban_storm.xml",
       "Safe project cloud asset reference rejected");
 auto const inherited=project_sky::parse("{}");
 check(inherited.mode=="procedural" && inherited.settings.enabled &&
       !inherited.cloud_profile.configured() && !inherited.explicitly_disabled,
       "Projects without a sky profile must inherit the procedural engine sky");
 auto const disabled=project_sky::parse(R"json({"sky":{"mode":"disabled"}})json");
 check(!disabled.settings.enabled && disabled.explicitly_disabled,
       "Explicit scene opt-out must override the engine sky");
 auto const drawable=project_sky::parse(
    R"json({"sky":{"mode":"drawable","drawable":"worlds/sky.ydd@layer"}})json");
 check(!drawable.settings.enabled && drawable.drawable=="worlds/sky.ydd@layer",
       "Explicit drawable sky must override the engine sky");
 env.reset();
 check(!env.snapshot().cloud_profile_active,"Cloud profile survived world reset");
 std::puts("PASS SkyCloudProfile: VFS XML, 3 layers, weather, validation, reset");
 return 0;
}catch(std::exception const& e){
 std::fprintf(stderr,"FAIL SkyCloudProfile: %s\n",e.what());return 1;
}
}
