// Provider-independent impact event schema, tested with a live Jolt drop.
#include <northstarcpp/physics_plugin.h>
#include <northstarcpp/physics_contact_impacts_plugin.h>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    HMODULE lib=LoadLibraryA(argv[1]);
    if(!lib)return 3;
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(lib,"northstar_module_query"));
    if(!query)return 4;
    auto* basic=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_PHYSICS,NORTHSTARCPP_PHYSICS_ABI);
    auto* extended=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_PHYSICS,NORTHSTARCPP_PHYSICS_IMPACTS_MODULE_ABI);
    if(!basic||!extended)return 5;
    auto physics=static_cast<NorthStarPhysicsApi const*>(basic->api);
    auto impacts=static_cast<NorthStarPhysicsImpactsApi const*>(extended->api);
    if(impacts->abi_version!=NORTHSTARCPP_PHYSICS_IMPACTS_ABI||
       impacts->size<sizeof(*impacts)||!impacts->drain)return 6;
    // Above a static platform, a 1500 kg object falls through 6m.
    NorthStarRigidBody bodies[2]{
        {0.f,0.f,0.f,2.f,0.f,0u},
        {0.f,8.f,0.f,1.f,1500.f,0u}
    };
    void* world=physics->create(bodies,2);
    if(!world)return 7;
    std::uint32_t found=0;
    float strongest=0.f;
    for(int step=0;step<300;++step) {
        if(!physics->step(world,1.f/120.f,0,0))return 8;
        NorthStarPhysicsImpactEvent events[64]{};
        auto const count=impacts->drain(world,events,64u);
        if(count>64u)return 9;
        for(std::uint32_t i=0;i<count;++i){
            auto const& e=events[i];
            if(!std::isfinite(e.estimated_energy_j)||
               !std::isfinite(e.estimated_normal_impulse_ns)||
               !std::isfinite(e.normal_approach_speed_mps))return 10;
            if((e.first_index==0&&e.second_index==1)||
               (e.first_index==1&&e.second_index==0)){
                if(e.estimated_energy_j>100.f){
                    ++found;strongest=std::max(strongest,e.estimated_energy_j);
                }
            }
        }
    }
    physics->destroy(world);
    FreeLibrary(lib);
    std::printf("Jolt pre-solve contact estimate events=%u maxEnergyJ=%.2f\n",
        found,strongest);
    return found>0?0:11;
}
