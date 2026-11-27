#include <northstarcpp/vfx_domain_systems.hpp>
#include "../engine/northstarcpp/modules/render/shared/weather/foliage_wind.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
using namespace northstarcpp::vfx;
static void check(bool b,char const* why){if(!b)throw std::runtime_error(why);}
int main(){
 try {
   Particle gust_particle;
   gust_particle.turbulence=8.f;
   gust_particle.seed=17;
   ParticlePool coarse, fine;
   check(coarse.spawn(gust_particle) && fine.spawn(gust_particle),"Gust particle rejected");
   coarse.advance(.25f);
   for(int i=0;i<16;++i) fine.advance(.25f/16.f);
   auto const coarse_pos=coarse.particles().front().position;
   auto const fine_pos=fine.particles().front().position;
   check(std::abs(coarse_pos.x-fine_pos.x)<1.e-5f && std::abs(coarse_pos.y-fine_pos.y)<1.e-5f &&
         std::abs(coarse_pos.z-fine_pos.z)<1.e-5f,"Gust drift depends on frame subdivision");
   EngineVfxSystem world;
   check(world.explode({0,1,0},1.5f,1.f),"Explosion rejected");
   check(world.pool().particles().size()==64,"Explosion particle count wrong");
   const auto first=world.visuals();
   world.advance(.025f,{0,2,0});
   check(world.visuals().size()==64,"Explosion advances incorrectly");
   const auto id=world.ignite({0,0,0},.6f,2.f);
   check(id!=0 && world.active_fires()==1,"Fire not started");
   for(int i=0;i<8;++i)world.advance(.05f,{0,2,0});
   bool sustainedFire=false;
   for(auto const& p:world.pool().particles())
       sustainedFire|=p.kind==ParticleKind::flame && p.age<.55f;
   check(sustainedFire,"Fire emitted no evolving particles");
   check(world.extinguish(id) && world.active_fires()==0 &&
       !world.extinguish(id),"Fire removal not idempotent");
   world.precipitation(WeatherSystem::Type::rain,1.f);
   world.advance(.20f,{0,1.7f,0});
   bool rain=false;for(auto const& p:world.pool().particles())
       rain|=p.kind==ParticleKind::rain;
   check(rain,"Weather rain did not spawn");
   world.precipitation(WeatherSystem::Type::snow,1.f);
   world.advance(.20f,{0,1.7f,0});
   bool snow=false;for(auto const& p:world.pool().particles())
       snow|=p.kind==ParticleKind::snow;
   check(snow,"Weather snow did not spawn");
   check(world.visuals(16).size()<=16,"Visual admission unbounded");
   // Contact effects require confirmed ground probes; not an imagined
   // infinite y=0 ground plane. One contact yields bounded splashes/ripples.
   std::array<WeatherSurfaceContact,5> contacts{};
   contacts[0]={{0.f,0.f,0.f},{0.f,1.f,0.f},true};
   world.weather_contacts(contacts);
   world.precipitation(WeatherSystem::Type::rain,1.f);
   world.weather_fog(.9f);
   bool splash=false,ripple=false,fog=false;
   for(int k=0;k<100;++k) {
       world.advance(.025f,{0.f,1.7f,0.f},
           [](Vector3 a,Vector3 b,float r)
               ->std::optional<ParticleSweepHit> {
               if(a.y>r && b.y<=r)
                   return ParticleSweepHit{
                       (a.y-r)/(a.y-b.y),{0.f,1.f,0.f}};
               return std::nullopt;
           });
       for(auto const& p:world.pool().particles()) {
           splash|=p.kind==ParticleKind::splash;
           ripple|=p.kind==ParticleKind::ripple;
           fog|=p.kind==ParticleKind::fog;
       }
   }
   check(splash&&ripple&&fog,"Weather contacts/fog did not produce native VFX");
   world.weather_contacts({});
   world.precipitation(WeatherSystem::Type::clear,0.f);
   world.weather_fog(0.f);
   for(int k=0;k<120;++k)world.advance(.025f,{0,1.7f,0});
   for(auto const& p:world.pool().particles())
       check(p.kind!=ParticleKind::splash&&p.kind!=ParticleKind::ripple&&
             p.kind!=ParticleKind::fog,
             "Weather surface particle did not expire");

   world.precipitation_mix(.65f,.55f);
   world.weather_wind(.08f);
   for(int i=0;i<10;++i)world.advance(.025f,{0,1.7f,0});
   check(std::abs(world.weather().rain_intensity()-.65f)<1.e-5f &&
         std::abs(world.weather().snow_intensity()-.55f)<1.e-5f,
         "Rain/snow crossfade targets lost");
   bool wind_drift=false;
   for(auto const& p:world.pool().particles())
       if(p.kind==ParticleKind::rain && p.velocity.x>2.f)
           wind_drift=true;
   check(wind_drift,"Weather wind not applied to precipitation");
   // Authoritative world wind is directional, not legacy scalar UV drift.
   const auto native_wind=SkyWindField::sample(5.,.02,225.,.50,10.,20.);
   world.weather_wind(native_wind);
   check(std::abs(world.pool().wind().x-float(native_wind.x_mps))<.0001f &&
         std::abs(world.pool().wind().z-float(native_wind.z_mps))<.0001f &&
         world.pool().wind().x<0.f && world.pool().wind().z<0.f,
         "VFX did not receive the SkyEnvironment wind direction");
   bool invalid_vector=false;
   try {world.weather_wind(SkyWindSample{NAN,0.,0.,1.});}
   catch(std::invalid_argument const&){invalid_vector=true;}
   check(invalid_vector,"Invalid vector weather wind accepted");
   world.advance(.10f,{5000.f,1.7f,0.f});
   for(auto const& p:world.pool().particles())
       if(p.kind==ParticleKind::rain||p.kind==ParticleKind::snow)
           check(p.position.x>4960.f,
                 "Teleported camera retained remote weather particles");
   world.reset();
   check(world.active_fires()==0 && world.pool().particles().empty() &&
       world.weather().type()==WeatherSystem::Type::clear,
       "VFX world did not reset");
   world.pool().set_budget(64);
   check(world.explode({0,0,0},2.f),"Second explosion rejected");
   check(world.explode({0,0,0},2.f),"Third explosion rejected");
   check(world.pool().particles().size()==64 &&
       world.pool().stats().evicted==64,
       "Pool did not enforce hard particle budget");
   for(int i=0;i<240;++i)world.advance(.025f,{});
   check(world.pool().particles().empty(),"Particles do not expire");
   bool invalid=false;
   try{world.precipitation(WeatherSystem::Type::rain,5.f);}
   catch(std::invalid_argument const&){invalid=true;}
   check(invalid,"Bad weather intensity accepted");
   // Deterministic wind advection and bounded curl-like turbulence.
   ParticlePool with_wind, same_wind, still_air;
   Particle probe{};
   probe.kind=ParticleKind::smoke;
   probe.seed=12345;
   probe.lifetime=3.f;
   probe.turbulence=.35f;
   with_wind.set_wind({3.f,0.f,1.f});
   same_wind.set_wind({3.f,0.f,1.f});
   check(with_wind.spawn(probe)&&same_wind.spawn(probe)&&
         still_air.spawn(probe),"Wind test spawn failed");
   for(int i=0;i<12;++i) {
       with_wind.advance(.025f);
       same_wind.advance(.025f);
       still_air.advance(.025f);
   }
   auto const& w=with_wind.particles().front().position;
   auto const& s=same_wind.particles().front().position;
   auto const& z=still_air.particles().front().position;
   check(w.x==s.x&&w.y==s.y&&w.z==s.z,
         "Particle wind is nondeterministic at fixed delta");
   check(w.x-z.x>.6f && w.z-z.z>.2f,
         "Particle field wind did not advect smoke");
   // Closed-form gravity/drag stays stable under timestep subdivision.
   Particle falling{};
   falling.kind=ParticleKind::spark;
   falling.position={0.f,10.f,0.f};
   falling.velocity={1.f,4.f,0.f};
   falling.gravity=9.81f;
   falling.damping=1.4f;
   falling.lifetime=3.f;
   ParticlePool large_step,small_steps;
   check(large_step.spawn(falling)&&small_steps.spawn(falling),
         "Gravity smoke spawn failed");
   large_step.advance(.20f);
   for(int i=0;i<4;++i)small_steps.advance(.05f);
   const auto& big=large_step.particles().front();
   const auto& sub=small_steps.particles().front();
   check(std::abs(big.position.y-sub.position.y)<.0001f &&
         std::abs(big.velocity.y-sub.velocity.y)<.0001f,
         "Damped gravity differs across timestep subdivision");
   bool rejected=false;
   try{with_wind.set_wind({200.f,0.f,0.f});}
   catch(std::invalid_argument const&){rejected=true;}
   check(rejected,"Invalid particle wind was accepted");
   Particle malformed{};
   malformed.turbulence=21.f;
   check(!with_wind.spawn(malformed),"Invalid turbulence was accepted");
   MeshAsset plant{};
   plant.minimum={0.f,0.f,0.f};
   plant.maximum={1.f,2.f,1.f};
   NorthStarRenderCube transform{};
   transform.rotation[0]=transform.rotation[4]=transform.rotation[8]=1.f;
   transform.size=1.f;
   FoliageWindResponse foliage{};
   foliage.anchor=0.f;
   foliage.strength=1.f;
   foliage.stiffness=0.f;
   foliage.max_bend_m=1.f;
   const auto gust=SkyWindField::sample(9.,.07,90.,.5,4.,8.);
   auto crown_offset=[&](float height) {
       auto deformer=render::weather::make_foliage_wind_deformer(
           foliage,gust,9.,plant,transform,{4.f,0.f,8.f});
       Vector3 offset{0.f,0.f,0.f},normal{0.f,1.f,0.f};
       deformer.apply(height,offset,normal);
       return offset;
   };
   const auto root=crown_offset(0.f),crown=crown_offset(2.f);
   check(root.x==0.f && root.z==0.f && crown.x>0.f,
         "Authored foliage bend or rigid root is incorrect");
   foliage.strength=0.f;
   const auto rigid=crown_offset(2.f);
   check(rigid.x==0.f && rigid.z==0.f,"Foliage wind deformed a rigid vertex");
   std::cout<<"PASS Engine.VFX: explosion, persistent fire, weather, bounded fallback, wind/turbulence\n";
   return 0;
 }catch(std::exception const& e){
   std::cerr<<"FAIL Engine.VFX "<<e.what()<<"\n";return 1;
 }
}
