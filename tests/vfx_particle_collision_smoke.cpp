#include <northstarcpp/vfx_domain_systems.hpp>
#include <cmath>
#include <cstdio>
#include <optional>
#include <stdexcept>
using namespace northstarcpp;
using namespace northstarcpp::vfx;
static void check(bool v,char const* m){if(!v)throw std::runtime_error(m);}
static ParticleSweep ground(float y){
 return [y](Vector3 a,Vector3 b,float r)->std::optional<ParticleSweepHit>{
  const float h=y+r;
  if(a.y>h&&b.y<=h)return ParticleSweepHit{(a.y-h)/(a.y-b.y),{0,1,0}};
  return std::nullopt;
 };
}
int main(){
 try{
  ParticlePool rain;Particle drop{};
  drop.kind=ParticleKind::rain;drop.position={0,1,0};
  drop.velocity={0,-100,0};drop.size=.004f;drop.lifetime=2;
  check(rain.spawn(drop),"rain spawn");
  std::vector<ParticleImpact> hits;
  rain.advance(.025f,ground(0),&hits);
  check(rain.particles().empty()&&hits.size()==1,"rain tunneling");
  check(hits[0].position.y<.01f&&rain.stats().collided==1,"impact point");
  ParticlePool snow;auto flake=drop;flake.kind=ParticleKind::snow;
  flake.position={0,10,0};flake.velocity={0,-45,0};flake.lifetime=10;
  flake.size=.027f;check(snow.spawn(flake),"snow spawn");hits.clear();
  snow.advance(.2f,ground(5),&hits);
  check(snow.particles().empty()&&hits.size()==1,"snow roof contact");
  ParticlePool sparks;Particle spark{};
  spark.kind=ParticleKind::spark;spark.position={0,1,0};
  spark.velocity={60,0,0};spark.lifetime=2;
  check(sparks.spawn(spark),"spark spawn");
  ParticleSweep wall=[](Vector3 a,Vector3 b,float r)
   ->std::optional<ParticleSweepHit>{
    float x=2.f-r;
    if(a.x<x&&b.x>=x)return ParticleSweepHit{(x-a.x)/(b.x-a.x),{-1,0,0}};
    return std::nullopt;
  };
  sparks.advance(.1f,wall);
  check(sparks.stats().collided==1&&sparks.particles()[0].position.x<2.f
      &&sparks.particles()[0].velocity.x<0,"spark wall bounce");
  ParticlePool dust;Particle mote{};
  mote.kind=ParticleKind::dust;mote.position={0,1,0};
  mote.velocity={4,-20,0};mote.lifetime=2;
  check(dust.spawn(mote),"dust spawn");
  dust.advance(.1f,ground(0));
  check(dust.stats().collided==1&&dust.particles()[0].position.y>0
      &&std::abs(dust.particles()[0].velocity.y)<.01f,"dust floor slide");
  ParticlePool no_world;check(no_world.spawn(drop),"spawn no physics");
  no_world.advance(.025f);
  check(no_world.stats().collided==0,"fabricated collision");
  EngineVfxSystem world;check(world.pool().spawn(drop),"world rain spawn");
  world.advance(.025f,{0,2,0},ground(0));
  bool splash=false,ripple=false;
  for(auto const& p:world.pool().particles()){
   splash|=p.kind==ParticleKind::splash;
   ripple|=p.kind==ParticleKind::ripple;
  }
  check(splash&&ripple,"real rain contact effects");
  bool aligned_splash=false;
  for(auto const& v:world.visuals())
   if(v.kind==std::uint8_t(ParticleKind::splash) && v.motion.y>.9f)
    aligned_splash=true;
  check(aligned_splash,"Rain splash lost physical contact normal");

  EngineVfxSystem storm;
  std::array<WeatherSurfaceContact,5> contacts{};
  contacts[0]={{7.f,0.f,7.f},{0.f,1.f,0.f},true};
  storm.weather_contacts(contacts);
  WeatherDeposition climate{};climate.rain=1.f;
  storm.weather_surface_conditions(climate);
  storm.precipitation(WeatherSystem::Type::rain,1.f);
  SkyWindSample wind{};wind.x_mps=10.;wind.speed_mps=10.;
  storm.weather_wind(wind);
  for(int i=0;i<25;++i) {
    Particle extra=drop;
    extra.position={5.f,.65f,5.f};
    extra.velocity={0.f,-20.f,0.f};
    check(storm.pool().spawn(extra),"tracked rain admission");
    storm.advance(.05f,{0.f,2.f,0.f},ground(0));
  }
  check(storm.pool().stats().collided>10,
        "Rain particles expired without confirmed ground collision");
  check(storm.surface_accumulation().sample({5.f,0.f,5.f}).wetness>.025f,
        "Impact location did not retain surface moisture");
  bool impact_patch=false;
  for(auto const& visual:storm.visuals())
    if(visual.kind==std::uint8_t(ParticleKind::wet_patch) &&
       std::abs(visual.position.x-5.f)<.15f &&
       std::abs(visual.position.z-5.f)<.15f)
      impact_patch=true;
  check(impact_patch,"World-anchored wet patch missing outside five camera probes");
  EngineVfxSystem without_collision;
  without_collision.precipitation(WeatherSystem::Type::rain,1.f);
  for(int i=0;i<25;++i)
    without_collision.advance(.05f,{0.f,2.f,0.f});
  check(without_collision.pool().stats().collided==0 &&
        without_collision.surface_accumulation().size()==0,
        "Rain invented a ground surface when physics was absent");
  world.reset();
  check(world.pool().stats().collided==0,"collision reset");
  std::puts("PASS swept VFX CCD: floor roof wall spark dust rain");
  return 0;
 }catch(std::exception const& e){
  std::fprintf(stderr,"FAIL VFX CCD: %s\\n",e.what());return 1;
 }
}
