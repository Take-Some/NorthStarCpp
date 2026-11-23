#include "../engine/northstarcpp/modules/render/shared/weather/weather_world_lighting.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp::render;
static void check(bool p,char const* message) {
    if(!p)throw std::runtime_error(message);
}
int main(){
    try {
        WeatherCloudShadow clear{};
        clear.coverage=0.f;
        WeatherCloudShadow storm{};
        storm.coverage=.97f;storm.thickness=.88f;
        float clear_sum=0.f,cloud_sum=0.f;
        bool varied=false;
        for(int i=0;i<25;++i)for(int j=0;j<25;++j) {
            auto p=WeatherPoint{float(i)*180.f,0.f,float(j)*180.f};
            auto daylight=weather_cloud_shadow(p,clear);
            auto dim=weather_cloud_shadow(p,storm);
            clear_sum+=daylight;cloud_sum+=dim;
            if(dim<.8f)varied=true;
            check(daylight==1.f && dim>=storm.ambient_floor && dim<=1.f,
                  "Cloud sun shadow escaped valid range");
        }
        check(varied && cloud_sum<clear_sum*.9f,
              "World cloud shadow map did not darken overcast terrain");
        check(weather_cloud_shadow({200.f,4000.f,300.f},storm)==1.f,
              "Clouds incorrectly shade locations above the cloud deck");
        storm.wind_offset_x=2100.f;
        auto a=weather_cloud_shadow({330.f,0.f,520.f},storm);
        storm.wind_offset_x+=830.f;
        auto next=weather_cloud_shadow({330.f,0.f,520.f},storm);
        check(std::abs(next-a)>.00001f,
              "Cloud shadow grid did not advect with weather wind");

        WeatherFogVolume fog{};
        const auto clear_fog=weather_integrate_fog(
            {0.f,1.f,0.f},{200.f,1.f,0.f},fog);
        check(clear_fog.transmittance==1.f && clear_fog.inscatter[0]==0.f,
              "Disabled volumetric fog altered color");
        fog.density=.008f;fog.base_height=0.f;fog.height_falloff=.025f;
        auto near=weather_integrate_fog(
            {0.f,1.f,0.f},{100.f,1.f,0.f},fog,.5f,24u);
        auto far=weather_integrate_fog(
            {0.f,1.f,0.f},{1000.f,1.f,0.f},fog,.5f,32u);
        check(far.transmittance<near.transmittance &&
              near.transmittance<1.f &&
              far.inscatter[0]>near.inscatter[0],
              "Volumetric fog violated Beer-Lambert transport");
        auto high=weather_integrate_fog(
            {0.f,500.f,0.f},{500.f,500.f,0.f},fog,.5f,24u);
        check(high.transmittance>near.transmittance,
              "Height fog failed to attenuate at high altitude");
        fog.sun_forward=.65f;
        auto forward=weather_integrate_fog(
            {0.f,1.f,0.f},{100.f,1.f,0.f},fog,1.f,24u);
        auto backward=weather_integrate_fog(
            {0.f,1.f,0.f},{100.f,1.f,0.f},fog,-1.f,24u);
        check(forward.inscatter[0]>backward.inscatter[0],
              "Forward atmospheric sun scattering is not anisotropic");
        std::puts("PASS WeatherWorldLighting: world shadows, wind, fog transport");
        return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"FAIL WeatherWorldLighting: %s\n",e.what());
        return 1;
    }
}
