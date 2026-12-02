#include <northstarcpp/sky_thunder_acoustics.hpp>
#include <northstarcpp/sky_environment.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
static void check(bool b,const char* what){if(!b)throw std::runtime_error(what);}
int main(){
 try {
  auto c=thunder_propagation({0,0,0},{343.2,0,0});
  check(c.valid&&std::abs(c.delay_seconds-1.)<.01,"1s thunder at 343m");
  auto f=thunder_propagation({0,0,0},{0,0,3432});
  check(f.valid&&std::abs(f.delay_seconds-10.)<.1,"10s thunder at 3.43km");
  auto w=thunder_propagation({0,0,0},{343.2,0,0},20.,{10.,0.,0.});
  auto against=thunder_propagation({0,0,0},{343.2,0,0},20.,{-10.,0.,0.});
  check(w.valid&&against.valid&&w.delay_seconds<c.delay_seconds &&
       against.delay_seconds>c.delay_seconds,"wind projection");
  check(thunder_propagation({0,0,0},{0,0,0}).valid,
        "coincident strike and listener must have zero delay");
  check(!thunder_propagation({NAN,0,0},{0,0,0}).valid,"reject invalid coordinates");
  SkySettings settings{};settings.enabled=true;
  SkyEnvironment sky{settings};
  sky.set_observer({100.,2.,200.});
  sky.set_weather_preset("storm");
  std::uint64_t last=0;
  int generated=0;
  for(int i=0;i<2100;++i) {
      sky.advance(1./60.);
      const auto strike=sky.snapshot().lightning_strike;
      if(strike.id &&strike.id!=last) {
          last=strike.id; ++generated;
          const double distance=std::hypot(strike.position.x-100.,
                                           strike.position.z-200.);
          check(distance>109.&&distance<321.,"Strike location not spatial");
          check(!strike.resolved,"Weather must not invent a ground hit");
          check(strike.origin.y>strike.position.y,
                "Storm bolt needs a cloud-space origin");
          check(strike.time_seconds>0.,"Strike timestamp missing");
      }
  }
  check(generated>=2 && generated<=7,"Charge-driven storm must generate bounded irregular events");
  check(sky.resolve_lightning_strike(last,{sky.lightning_strike().position.x,27.5,sky.lightning_strike().position.z}),"Collision hit should resolve pending strike");
  const auto before=sky.snapshot().lightning_strike.id;
  sky.register_lightning_strike({321.,24.,-440.});
  const auto manual=sky.snapshot().lightning_strike;
  check(manual.id==before+1&&manual.position.x==321.&&manual.position.y==24. &&
        manual.position.z==-440.&&manual.resolved,
        "Authoritative world hit was not preserved");
  sky.reset();
  check(sky.snapshot().lightning_strike.id==0,"Reset must forget stale strike");
  std::cout<<"PASS SkyThunder: sound travel, wind, auto strike IDs, explicit hit positions\n";
  return 0;
 }catch(std::exception const& e){std::cerr<<"FAIL SkyThunder: "<<e.what()<<"\n";return 1;}
}
