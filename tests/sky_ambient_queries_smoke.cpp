#include <northstarcpp/sky_ambient_queries.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <thread>
using namespace northstarcpp;
static void require(bool ok,char const* why) {
    if(!ok)throw std::runtime_error(why);
}
static SkyAmbientSample wait(SkyAmbientQueries& work,std::uint64_t ticket) {
    for(int i=0;i<2000;++i) {
        if(auto result=work.take(ticket))return *result;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("Sky ambient worker did not complete within 2 sec");
}
int main() {
    try {
        SkySettings config{};
        config.enabled=true;
        config.time_of_day=12;
        config.latitude_degrees=0;
        config.day_of_year=81;
        SkyEnvironment world{config};
        SkyEnvironmentVolume indoors{};
        indoors.id="interior";
        indoors.center={25,0,0};
        indoors.half_extents={10,10,10};
        indoors.fade_distance=0.;
        indoors.priority=50;
        indoors.values={.sun_intensity=.1,.moon_intensity=.1,
                         .cloud_coverage=.2,.fog_density=.18,
                         .haze=.8,.star_density=0.};
        world.configure_volumes({indoors});
        SkyAmbientQueries worker;
        auto const outdoors=worker.request(world,{0,0,0});
        auto const interior=worker.request(world,{25,0,0});
        require(bool(outdoors)&&bool(interior)&&*outdoors!=*interior,
                "Expected two unique sky ambient tickets");
        // Isolation: submitted snapshots never follow later world mutations.
        world.clear_volumes();
        auto const a=wait(worker,*outdoors);
        auto const b=wait(worker,*interior);
        require(a.active_volumes==0 && b.active_volumes==1,
                "The worker lost its captured immutable environment profile");
        require(std::abs(b.fog_density-.18)<1e-8,
                "Asynchronous interior atmosphere was not sampled");
        require(std::abs(a.fog_density)<1e-8,
                "Asynchronous exterior sample leaked interior fog");
        require(worker.completed()==0,"Consumed results must be released");
        require(!worker.take(*interior).has_value(),
                "A ticket must not return the same result twice");
        bool invalid=false;
        try {worker.request(world,
            {std::numeric_limits<double>::quiet_NaN(),0,0});}
        catch(std::invalid_argument const&) {invalid=true;}
        require(invalid,"Worker must reject non-finite coordinates");
        std::puts("PASS sky ambient async: unique tickets, snapshot isolation, spatial fog");
        return 0;
    } catch(std::exception const& e) {
        std::fprintf(stderr,"FAIL sky ambient async: %s\n",e.what());
        return 1;
    }
}
