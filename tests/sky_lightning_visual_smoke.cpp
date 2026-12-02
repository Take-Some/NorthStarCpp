#include <northstarcpp/sky_lightning_bolt.hpp>
#include <northstarcpp/sky_thunder_acoustics.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
static void check(bool pass,char const* why) {
 if(!pass)throw std::runtime_error(why);
}
int main(){
 try {
  SkyLightningStrike s{2,{75,31,-15},10.,{75,2300,-15},false};
  check(!build_sky_lightning_bolt(s,{5,5,5},10.05).visible,
    "Unresolved event must not show fake contact");
  s.resolved=true;
  auto one=build_sky_lightning_bolt(s,{5,5,5},10.05);
  auto two=build_sky_lightning_bolt(s,{5,5,5},10.05);
  check(one.visible&&!one.triangles.empty()&&
        one.triangles.size()%3==0&&one.triangles.size()<16000,
        "Bolt needs bounded visible triangle geometry");
  check(one.triangles.size()==two.triangles.size(),
        "Stable stroke geometry across rendering frames");
  for(std::size_t i=0;i<one.triangles.size();++i){
   auto a=one.triangles[i],b=two.triangles[i];
   check(a.x==b.x&&a.y==b.y&&a.z==b.z&&a.rgb==b.rgb,
      "Bolt must be deterministic for the same event ID");
  }
  check(northstarcpp_triangle_radiance_scale(0xffffffu)==1.f, "Legacy RGB unchanged");
  bool hdr=false;for(auto const& v:one.triangles)hdr|=northstarcpp_triangle_radiance_scale(v.rgb)>1.f;
  check(hdr,"Lightning must submit real HDR vertex radiance");
  double max_y=-1.e9,min_y=1.e9;
  for(auto const& v:one.triangles){
   max_y=std::max(max_y,double(v.y));
   min_y=std::min(min_y,double(v.y));
   check(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z),
         "No invalid GPU vertices");
  }
  check(max_y>2200.&&min_y<31.1,"Bolt must connect cloud to 31m roof");
  check(!build_sky_lightning_bolt(s,{5,5,5},10.5).visible,
        "Expired discharge must be invisible");
  check(!build_sky_lightning_bolt(s,{5,5,5},9.99).visible,
        "No flash before world event time");
  auto sound=thunder_propagation({s.position.x,s.position.y,s.position.z},
                                {5,5,5});
  check(sound.valid&&sound.distance_m>0.&&sound.delay_seconds>0.,
        "Visual and thunder must share actual impact position");
  std::cout<<"PASS lightning geometry: actual roof height, deterministic branches, expiration, acoustic contact\n";
  return 0;
 }catch(std::exception const& e) {
  std::cerr<<"FAIL lightning geometry: "<<e.what()<<"\n";
  return 1;
 }
}
