#include "../engine/northstarcpp/modules/render/shared/weather/weather_frame_graph.hpp"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
using namespace northstarcpp::render;
static void check(bool condition,char const* message){
    if(!condition)throw std::runtime_error(message);
}
int main() {
    try {
        auto weather=make_weather_frame_graph();
        auto const plan=weather.graph.compile();
        auto const& r=weather.resources;
        check(plan.passes.size()==9,"Missing weather GPU stages");
        check(plan.lifetimes[r.particles].first==1 &&
              plan.lifetimes[r.particles].second==7,
              "Particle SSBO was not retained across draw");
        check(plan.lifetimes[r.cloud_shadow].first==3 &&
              plan.lifetimes[r.cloud_shadow].second==6,
              "Cloud shadows must feed deferred scene lighting");
        check(plan.lifetimes[r.fog_history].first==5 &&
              plan.lifetimes[r.fog_history].second==6,
              "Froxel history must feed deferred fog");
        auto const& collide=plan.passes[2];
        bool depth_srv=false,uav_hazard=false;
        for(auto const& access:collide.transitions){
            if(access.resource==r.depth &&
               access.after==ResourceAccess::ShaderRead)depth_srv=true;
            if(access.resource==r.particles &&
               access.before==ResourceAccess::StorageWrite &&
               access.after==ResourceAccess::StorageWrite)uav_hazard=true;
        }
        check(depth_srv && uav_hazard,
              "Depth or particle UAV synchronization is missing");
        auto const& draw=plan.passes[7];
        check(std::find(draw.barriers.begin(),draw.barriers.end(),
                        r.particles)!=draw.barriers.end(),
              "Weather particles missing compute -> graphics barrier");
        check(std::any_of(draw.transitions.begin(),draw.transitions.end(),
                [&](auto const& transition){
                    return transition.resource==r.depth &&
                        transition.before==ResourceAccess::ShaderRead &&
                        transition.after==ResourceAccess::DepthRead;
                }),"Weather sprite depth read layout transition missing");
        std::puts("PASS Weather RenderGraph: 9 staged GPU passes, resources, UAV hazards");
        return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"FAIL Weather RenderGraph: %s\n",e.what());
        return 1;
    }
}
