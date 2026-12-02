// Native authored multi-band cloud profile, using the existing world Sky clock.
#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_project_config.hpp>
#include <fstream>
#include <iterator>
#include <limits>
#include <locale>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp;
void check(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
void check_same_layer(SkyCloudLayer const& a,SkyCloudLayer const& b) {
 check(a.band==b.band && a.enabled==b.enabled && a.bottom_km==b.bottom_km &&
       a.top_km==b.top_km && a.coverage==b.coverage && a.density==b.density &&
       a.wind_x==b.wind_x && a.wind_z==b.wind_z &&
       a.light_scattering==b.light_scattering,"Cloud profile round-trip lost authoring data");
}
template<class Function> void check_rejected(Function&& fn,char const* message) {
 bool rejected=false;
 try{fn();}catch(std::exception const&){rejected=true;}
 check(rejected,message);
}
struct CommaDecimal final:std::numpunct<char> {
 char do_decimal_point() const override{return ',';}
};
struct ScopedLocale final {
 std::locale previous=std::locale();
 ScopedLocale(){std::locale::global(std::locale(previous,new CommaDecimal));}
 ~ScopedLocale(){std::locale::global(previous);}
};
void persistence_regressions(SkyCloudProfile const& profile) {
 const auto canonical=profile.serialize();
 auto embedded_nul=canonical;
 embedded_nul.push_back('\0');
 embedded_nul+="ignored malformed suffix";
 check_rejected([&]{SkyCloudProfile::parse(embedded_nul);},
                "Cloud XML accepted an embedded NUL and ignored its suffix");
 const auto restored=SkyCloudProfile::parse(canonical);
 check(restored.serialize()==canonical,"Cloud profile save is not deterministic");
 for(std::size_t i=0;i<SkyCloudProfile::max_layers;++i)
   check_same_layer(profile.layers()[i],restored.layers()[i]);

 // An old minimal version-1 profile still receives its documented defaults.
 auto legacy=SkyCloudProfile::parse(R"xml(<cloudProfile version="1">
   <layer band="cirrus" bottomKm="7" topKm="8" coverage=".25"/>
 </cloudProfile>)xml");
 check(legacy.layers()[1].enabled && legacy.layers()[1].density==1. &&
       legacy.layers()[1].wind_x==1. && legacy.layers()[1].wind_z==.25 &&
       legacy.layers()[1].light_scattering==1.,"Legacy cloud defaults changed");
 auto padded=SkyCloudProfile::parse(R"xml(<?xml version="1.0" encoding="utf-8"?>
 <cloudProfile version="1"><layer band="low" enabled=" false "
   bottomKm=" 1.5 " topKm="3" coverage=".25"/></cloudProfile>)xml");
 check(!padded.layers()[0].enabled && padded.layers()[0].bottom_km==1.5,
       "Existing XML declaration or padded values became invalid");
 auto sparse=SkyCloudProfile::parse(legacy.serialize());
 check(!sparse.layers()[0].enabled && sparse.layers()[1].enabled &&
       !sparse.layers()[2].enabled,"Sparse cloud save enabled absent bands");
 for(std::size_t i=0;i<SkyCloudProfile::max_layers;++i)
   check_same_layer(legacy.layers()[i],sparse.layers()[i]);

 SkyCloudLayer precision{};
 precision.band=SkyCloudBand::Anvil;precision.enabled=false;
 precision.bottom_km=std::nextafter(3.1,4.);
 precision.top_km=std::nextafter(6.2,7.);
 precision.coverage=std::nextafter(.47,1.);
 precision.density=std::nextafter(1.3,2.);
 precision.wind_x=-std::nextafter(.87,1.);
 precision.wind_z=std::nextafter(.13,1.);
 precision.light_scattering=std::nextafter(2.4,3.);
 SkyCloudProfile precise;
 precise.configure({precision});
 const auto precise_xml=precise.serialize();
 {
   ScopedLocale locale;
   check(precise.serialize()==precise_xml,"Cloud XML serialization depends on desktop locale");
   auto localized=SkyCloudProfile::parse(precise_xml);
   check_same_layer(precision,localized.layers()[2]);
   check(!localized.layers()[2].enabled,"Save lost an explicitly disabled authored layer");
 }
 check_rejected([]{SkyCloudProfile{}.serialize();},"Unconfigured cloud profile was serialized");
 check_rejected([]{SkyCloudProfile::parse("<cloudProfile version='2'/>");},
                "Future cloud profile version accepted");
 for(auto const* attribute:{"density='bad'","windX='nan'","windZ='1e400'",
                            "lightScattering='1garbage'","enabled='maybe'",
                            "coverge='.5'","coverage='.2'"}) {
   auto malformed=std::string("<cloudProfile version='1'><layer band='low' ")+
       "bottomKm='1' topKm='3' coverage='.5' "+attribute+"/></cloudProfile>";
   check_rejected([&]{SkyCloudProfile::parse(malformed);},
                  "Malformed cloud attribute silently defaulted or was ignored");
 }
 check_rejected([]{SkyCloudProfile::parse(R"xml(<cloudProfile version="1">
   <layer band="low" bottomKm="1" topKm="3" coverage=".5"><noise/></layer>
 </cloudProfile>)xml");},"Nested cloud profile content accepted");
 check_rejected([]{SkyCloudProfile::parse(R"xml(<cloudProfile version="1">unexpected
   <layer band="low" bottomKm="1" topKm="3" coverage=".5"/>
 </cloudProfile>)xml");},"Unexpected cloud profile text accepted");
 auto invalid=precision;
 invalid.density=std::numeric_limits<double>::quiet_NaN();
 check_rejected([&]{precise.configure({invalid});},"NaN cloud optical density accepted");
 check_same_layer(precision,precise.layers()[2]);
 invalid=precision;invalid.band=static_cast<SkyCloudBand>(255);
 check_rejected([&]{precise.configure({invalid});},"Invalid cloud band index accepted");
 check_same_layer(precision,precise.layers()[2]);
}
int main(){
try{
 std::ifstream file("engine/northstarcpp/resources/sharedAssets/clouds/urban_storm.xml");
 check(bool(file),"Cloud VFS asset missing");
 std::string xml((std::istreambuf_iterator<char>(file)),{});
 auto profile=SkyCloudProfile::parse(xml);
 check(profile.configured(),"Cloud profile not configured");
 check(profile.layers()[0].enabled&&profile.layers()[1].enabled&&
       profile.layers()[2].enabled,"Cloud band missing");
 persistence_regressions(profile);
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
 env.set_weather_preset("overcast");
 const auto overcast=env.snapshot();
 check(overcast.settings.cloud_coverage>.85 && overcast.convective_clouds<.30,
       "Cloudy weather with an authored anvil became a thunderstorm");
 env.set_weather_preset("clear");
 const auto clear=env.snapshot();
 check(clear.settings.cloud_coverage<changed.settings.cloud_coverage &&
       clear.cloud_layers[0].coverage<.20 && clear.convective_clouds<.20,
       "Clear weather left the authored storm deck in place");
 env.set_weather_preset("storm",2.);
 env.advance(1.);
 const auto middle=env.snapshot();
 env.advance(1.);
 const auto storm=env.snapshot();
 for(std::size_t i=0;i<profile.layers().size();++i) {
   check(clear.cloud_layers[i].coverage<middle.cloud_layers[i].coverage &&
         middle.cloud_layers[i].coverage<storm.cloud_layers[i].coverage,
         "Weather transition did not change occupied area of each band");
   check(storm.cloud_layers[i].density==profile.layers()[i].density &&
         storm.cloud_layers[i].bottom_km==profile.layers()[i].bottom_km &&
         storm.cloud_layers[i].wind_x==profile.layers()[i].wind_x,
         "Coverage changed authored density, altitude or wind");
 }
 check(storm.convective_clouds>.5 && storm.revision>=old_revision,
       "Storm cloud layer lost its weather channel");
 env.clear_weather_preset();
 settings.cloud_coverage=0.;
 env.configure(settings);
 const auto cloudless=env.snapshot();
 check(cloudless.settings.cloud_coverage==0. && cloudless.convective_clouds==0.,
       "Zero project cloud coverage did not clear the authored bands");
 auto varying_density=changed.cloud_layers;
 varying_density[0].density*=.25;
 check(SkyCloudProfile::aggregate_coverage(varying_density)==
       SkyCloudProfile::aggregate_coverage(changed.cloud_layers),
       "Opacity controls the reported area covered by the cloud profile");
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
 std::puts("PASS SkyCloudProfile: VFS XML, lossless persistence, locale, 3 layers, weather, validation, reset");
 return 0;
}catch(std::exception const& e){
 std::fprintf(stderr,"FAIL SkyCloudProfile: %s\n",e.what());return 1;
}
}
