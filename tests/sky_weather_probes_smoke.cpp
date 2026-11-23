#include <northstarcpp/sky_weather_probes.hpp>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp;

static void require(bool pass,char const* error) {
    if(!pass)throw std::runtime_error(error);
}
int main(){
    try {
        SkyWeatherProbes probes;
        require(probes.exposure()==1.f,"Initial outdoor exposure");
        PhysicsGroundProbe hit{};
        Vector3 camera{0.f,1.65f,0.f};
        hit.hit=true;
        hit.point={0.f,3.1f,0.f};
        hit.normal={0.f,1.f,0.f};
        require(SkyWeatherProbes::roof_hit(hit,camera),
                "Overhead physics contact must shelter precipitation");
        require(!SkyWeatherProbes::ground_hit(hit,camera).valid,
                "Roof must not become a puddle contact");
        hit.point={0.f,0.f,0.f};
        require(!SkyWeatherProbes::roof_hit(hit,camera),
                "Ground must not shelter weather");
        auto contact=SkyWeatherProbes::ground_hit(hit,camera);
        require(contact.valid && std::abs(contact.position.y)<.0001f,
                "Ground must be anchored to actual raycast contact");
        hit.normal={1.f,0.f,0.f};
        require(!SkyWeatherProbes::ground_hit(hit,camera).valid,
                "Vertical walls are not puddle surfaces");
        hit.hit=false;hit.point={0,0,0};hit.normal={0,1,0};
        require(!SkyWeatherProbes::ground_hit(hit,camera).valid,
                "Ray misses cannot create fake ground splashes");
        probes.reset();
        require(probes.exposure()==1.f,"Reset must restore outdoor exposure");
        std::puts("PASS SkyWeatherProbes: real contact/roof/miss/wall classification");
        return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"FAIL SkyWeatherProbes: %s\n",e.what());return 1;
    }
}
