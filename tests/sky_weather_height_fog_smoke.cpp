#include "../engine/northstarcpp/modules/render/shared/fog/height_fog.hpp"
#include <cmath>
#include <cstdio>
#include <stdexcept>
static void check(bool v,char const* message){
    if(!v)throw std::runtime_error(message);
}
int main() {
    try {
        namespace render=northstarcpp::render;
        check(render::height_fog_extinction(100.f,0.f,0.f,0.f)==0.f,
              "Zero fog density must not change the scene");
        constexpr float density=.008f,range=100.f,start=2.f,end=65.f;
        float integrated=0.f;
        for(int i=0;i<2048;++i){
            const auto h=start+(end-start)*(float(i)+.5f)/2048.f;
            integrated+=std::exp(-.025f*h)*range/2048.f;
        }
        const auto reference=1.f-std::exp(-density*integrated);
        const auto actual=render::height_fog_extinction(
            range,start,end,density);
        check(std::abs(actual-reference)<.001f,
              "Exponential fog must use exact Beer-Lambert height integral");
        const auto near=render::height_fog_extinction(
            20.f,1.7f,1.7f,density);
        const auto far=render::height_fog_extinction(
            200.f,1.7f,1.7f,density);
        check(far>near,"Fog must grow with distance");
        const auto high=render::height_fog_extinction(
            200.f,600.f,600.f,density);
        check(high<near,"High altitude must have lower haze");
        std::puts("PASS HeightFog: exact integral, zero, height and distance");
        return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"FAIL HeightFog: %s\n",e.what());return 1;
    }
}
