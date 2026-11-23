#include "../engine/northstarcpp/modules/render/shared/vfx/gpu_particle_assets.hpp"
#include <fstream>
#include <iterator>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp::render::particles;
static void check(bool ok,char const* error) {
    if(!ok)throw std::runtime_error(error);
}
int main(){
try {
    std::ifstream source("engine/northstarcpp/resources/sharedAssets/particles/gpu_smoke.nptfx");
    check(bool(source),"Missing VFS GPU particle graph");
    const std::string xml((std::istreambuf_iterator<char>(source)),{});
    auto effect=parse_effect(xml);
    check(effect.id=="smoke_gpu"&&effect.emitters.size()==2,
          "Particle graph XML did not preserve emitters");
    DispatchPlanner planner(4096);
    auto result=planner.plan(.1f,0,effect.emitters.data(),
                             static_cast<std::uint32_t>(effect.emitters.size()));
    check(result.spawn_count==7u||result.spawn_count==8u,
          "Particle authored rates not used in GPU dispatch");
    bool invalid=false;
    try{parse_effect("<!DOCTYPE x><particleEffect version='1' id='bad'/>");}
    catch(std::exception const&){invalid=true;}
    check(invalid,"Unsafe external/DTD declarations accepted");
    invalid=false;
    try{parse_effect(R"xml(<particleEffect version="1" id="oops">
        <emitter id="1" kind="2" rate="-2"/>
      </particleEffect>)xml");}catch(std::exception const&){invalid=true;}
    check(invalid,"Negative particle rate accepted");
    std::puts("PASS GPU particle authored .nptfx XML / VFS / planner");
    return 0;
}catch(std::exception const& e){
    std::fprintf(stderr,"FAIL GPU particle XML: %s\n",e.what());return 1;
}
}
