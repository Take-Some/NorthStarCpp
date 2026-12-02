#include <northstarcpp/sky_environment.hpp>
#include <iostream>
#include <stdexcept>
#include <cmath>
using namespace northstarcpp;
static void check(bool c,const char* why){if(!c)throw std::runtime_error(why);}
static bool near(double a,double b,double eps=1e-6){return std::abs(a-b)<eps;}
int main(){try {
    SkySettings settings{};settings.enabled=true;settings.wind_gustiness=0.;
    SkyEnvironment a(settings),b(settings);
    a.set_weather_preset("clear");b.set_weather_preset("clear");
    SkyAtmosphereFeature cell;cell.id=7;cell.x=1000;cell.z=200;
    cell.radius_m=400;cell.radius_z_m=250;cell.velocity_x=10;
    cell.cloud_base_m=1800;cell.humidity=.96;
    a.configure_atmosphere({cell});b.configure_atmosphere({cell});
    auto center=a.snapshot_at({1000,0,200}),outside=a.snapshot_at({0,0,0});
    check(center.rain_intensity>.99&&outside.rain_intensity==0,"Localized precipitation");
    check(center.pressure_hpa<outside.pressure_hpa&&center.relative_humidity>outside.relative_humidity,"Local pressure/humidity");
    check(center.dew_point_celsius<=center.air_temperature_celsius,"Dew point bound");
    check(a.wind_at({1000,630,200}).y_mps>5.9,"Updraft");
    check(a.wind_at({1250,630,200}).y_mps<0.,"Downdraft");
    check(a.wind_at({0,630,0}).y_mps==0.,"No spurious remote vertical wind");
    a.set_observer({0,0,0});b.set_observer({-5000,900,8000});
    std::vector<SkyLightningStrike> one,two;
    auto step=[&](SkyEnvironment& e,double dt,int count,auto& events){
        std::uint64_t last=0;
        for(int i=0;i<count;++i){e.advance(dt);auto s=e.lightning_strike();
            if(s.id&&s.id!=last){events.push_back(s);last=s.id;}}
    };
    step(a,1./30.,1800,one);step(b,1./120.,7200,two);
    check(one.size()>=4&&one.size()==two.size(),"Independent stable storm events");
    for(std::size_t i=0;i<one.size();++i){
        auto x=one[i],y=two[i];
        check(x.storm_cell_id==7&&!x.resolved&&near(x.origin.y,1800),"Physical candidate attribution");
        check(near(x.position.x,y.position.x)&&near(x.position.z,y.position.z)&&near(x.time_seconds,y.time_seconds),"FPS/observer invariance");
    }
    check(a.snapshot_at({1600,0,200}).rain_intensity>.99&&
          a.snapshot_at({1000,0,200}).rain_intensity==0.,"Cell advection");
    SkyAtmosphereFeature front;front.id=8;front.kind=SkyAtmosphereKind::weather_front;
    front.weather=SkyWeatherDirector::preset("rain");front.radius_m=100;front.velocity_x=5.;
    SkyEnvironment f(settings);f.set_weather_preset("clear");f.configure_atmosphere({front});
    check(f.snapshot_at({-150,0,0}).rain_intensity>.79&&f.snapshot_at({150,0,0}).rain_intensity==0.,"Front separates air masses");
    check(near(f.snapshot_at({0,0,0}).rain_intensity,.4),"Continuous front transition");
    for(int i=0;i<40;++i)f.advance(1.);
    check(f.snapshot_at({150,0,0}).rain_intensity>.4,"Moving front crosses fixed location");
    check(near(atmosphere_pressure(0),1013.25)&&atmosphere_pressure(1000)<900,"Pressure altitude");
    check(near(atmosphere_dew_point(20.,1.),20.),"Saturated dew point");
    bool invalid=false;try{f.configure_atmosphere({front,front});}catch(std::invalid_argument const&){invalid=true;}
    check(invalid&&f.atmosphere_frame().active(),"Transactional feature validation");
    SkyAtmosphereFeature temporary=cell;temporary.duration_seconds=10.;
    SkyEnvironment dying(settings);dying.configure_atmosphere({temporary});
    check(dying.snapshot_at({1000,0,200}).rain_intensity==0.,"Cell birth");
    for(int i=0;i<3;++i)dying.advance(1.);
    check(dying.snapshot_at({1030,0,200}).rain_intensity>.99,"Mature cell");
    for(int i=0;i<8;++i)dying.advance(1.);
    check(dying.snapshot_at({1110,0,200}).rain_intensity==0.,"Cell dissipation");
    auto paused=a.settings();paused.paused=true;a.configure(paused);
    double time=a.atmosphere_frame().age_seconds;a.advance(.5);
    check(near(time,a.atmosphere_frame().age_seconds),"Pause");
    a.clear_atmosphere();check(a.snapshot_at({1600,0,200}).rain_intensity==0.,"Clear spatial override");
    SkyEnvironment multiple(settings);
    std::vector<SkyAtmosphereFeature> cells;
    for(unsigned i=0;i<64;++i){auto f=cell;f.id=100+i;f.x+=i*2000.;cells.push_back(f);}
    multiple.configure_atmosphere(cells);
    bool simultaneous=false;
    std::uint64_t last_id=0;
    unsigned resolved=0;
    for(int i=0;i<200;++i){
        multiple.advance(.1);
        unsigned new_events=0;
        for(auto const& strike:multiple.lightning_strikes()){
            if(strike.id<=last_id)continue;
            ++new_events;
            check(!strike.resolved&&strike.storm_cell_id>=100,"Every cell retains its own identity");
            check(multiple.resolve_lightning_strike(strike.id,{strike.position.x,25.,strike.position.z}),"Resolve each event separately");
            check(!multiple.resolve_lightning_strike(strike.id,{0.,0.,0.}),"Duplicate resolution refused");
            ++resolved;
        }
        if(new_events>1)simultaneous=true;
        last_id=multiple.lightning_strike().id;
    }
    check(simultaneous&&resolved>=64,"Simultaneous discharge events retained");
    multiple.register_lightning_strike({20.,15.,30.});
    auto first=multiple.lightning_strike().id;
    multiple.register_lightning_strike({50.,15.,30.});
    auto second=multiple.lightning_strike().id;
    check(second==first+1&&multiple.lightning_strikes().size()>=2,"Explicit simultaneous events");
    multiple.clear_atmosphere();
    for(int i=0;i<40;++i)multiple.advance(.1);
    check(multiple.lightning_strikes().empty(),"Expired journal entries reclaimed");
    std::cout<<"PASS multi-lightning journal: "<<resolved<<" unique physical candidates, simultaneous events retained\n";

    std::cout<<"PASS SpatialAtmosphere: advection, fronts, local precipitation/pressure/dew point, convection, "<<one.size()<<" strikes at 30/120 Hz, lifecycle, validation, pause\n";
    return 0;
}catch(std::exception const& e){std::cerr<<"FAIL SpatialAtmosphere: "<<e.what()<<"\n";return 1;}}
