#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_wind_body_response.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace northstarcpp;
static void check(bool ok,char const* message) {
    if(!ok)throw std::runtime_error(message);
}
static bool near(double a,double b,double eps=1.e-5) {
    return std::abs(a-b)<=eps;
}
int main() {
    try {
        SkySettings settings{};
        settings.enabled=true;
        settings.cloud_speed=0.;
        settings.wind_gustiness=0.;
        SkyEnvironment sky{settings};
        check(near(sky.wind_at({0.,0.,0.}).speed_mps,0.),"Calm must be calm");
        SkyWindSource gust{};
        gust.kind=SkyWindSourceKind::gust_front;
        gust.radius_m=12.;
        gust.speed_mps=30.;
        gust.direction_x=1.;
        gust.direction_z=0.;
        sky.configure_wind_sources({gust});
        sky.advance(.5);
        check(sky.wind_at({0.,0.,0.}).x_mps>29.,"Local gust must affect calm environment");
        check(near(sky.wind_at({20.,0.,0.}).speed_mps,0.),"Emitter must fade outside radius");
        check(near(sky.wind_at({0.,25.,0.}).speed_mps,0.),"Emitter needs vertical falloff");
        const auto prior_frame=sky.wind_frame();
        sky.clear_wind_sources();
        check(sky.wind_source_count()==0,"Clear emitter registry");
        check(prior_frame.at(0.,0.,0.).speed_mps>29.,"Frame retains immutable emitter snapshot");
        check(near(sky.wind_at({0.,0.,0.}).speed_mps,0.),"Clear must remove effects");
        SkyWindSource vortex=gust;
        vortex.kind=SkyWindSourceKind::vortex;
        vortex.radius_m=20.;
        vortex.speed_mps=40.;
        sky.configure_wind_sources({vortex});
        auto swirl=sky.wind_at({8.,0.,0.});
        check(swirl.z_mps>0.&&std::abs(swirl.x_mps)<1.e-5,
              "Vortex needs tangential force");
        SkyWindSource wash=gust;
        wash.kind=SkyWindSourceKind::downwash;
        wash.radius_m=20.;
        sky.configure_wind_sources({wash});
        check(sky.wind_at({0.,0.,0.}).y_mps<0.,"Downwash pushes down");
        SkyWindSource thermal=gust;
        thermal.kind=SkyWindSourceKind::thermal;
        sky.configure_wind_sources({thermal});
        check(sky.wind_at({0.,0.,0.}).y_mps>0.,"Thermal lifts particles");
        SkyWindSource blast=gust;
        blast.kind=SkyWindSourceKind::radial_blast;
        blast.start_seconds=2.;
        blast.duration_seconds=1.;
        sky.configure_wind_sources({blast});
        check(near(sky.wind_at({0.,0.,0.}).speed_mps,0.),
              "Timed source must wait for its start");
        sky.advance(.5);
        sky.advance(.5);
        sky.advance(.5);
        sky.advance(.5);
        check(sky.wind_at({3.,0.,0.}).x_mps>0.,"Active blast has radial force");
        sky.advance(.5);
        sky.advance(.5);
        sky.advance(.5);
        check(near(sky.wind_at({3.,0.,0.}).speed_mps,0.),
              "Expired source must stop");
        SkyWindBodyResponse response{};
        response.projected_area_m2=1.5;
        auto const moving=wind_body_impulse({30.,0.,30.,1.,0.},
            {0.,0.,0.},10.,1./60.,response);
        check(moving.x>0.&&moving.x<=95.,"Aerodynamic impulse bounded and directional");
        check(near(wind_body_impulse({30.,0.,30.,1.,0.},
            {0.,0.,0.},0.,1./60.,response).x,0.),
            "Static mass must receive zero impulse");
        check(near(wind_body_impulse({30.,0.,30.,1.,0.},
            {30.,0.,0.},10.,1./60.,response).x,0.),
            "Matching body velocity cancels aerodynamic drag");
        check(near(wind_body_impulse({30.,0.,30.,1.,0.},
            {0.,0.,0.},10.,0.,response).x,0.),
            "No impulse at zero delta time");
        std::cout<<"sky_wind_interactions_smoke PASS\n";
    }catch(std::exception const& error) {
        std::cerr<<"sky_wind_interactions_smoke FAIL: "<<error.what()<<"\n";
        return 1;
    }
}
