// Real project VFS TimeCycle contract; C++17 matches Boost vendor ABI.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/sky_project_config.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
int main() {
 try {
    northstarcpp::AssetStore assets;
    assets.mount_project_assets("../Projects/KaylaNightCity",
        "engine/northstarcpp/resources/sharedAssets");
    const auto sky=northstarcpp::project_sky::load(assets,"main.nscn");
    if(sky.timecycle_profile!="timecycles/highway101_prologue.xml")
        throw std::runtime_error("Scene VFS TimeCycle link absent");
    if(sky.timecycle.keys.size()!=4 || sky.timecycle.volumes.size()!=2)
        throw std::runtime_error("Night City VFS TimeCycle asset did not load");
    northstarcpp::SkyEnvironment instance(sky.settings);
    instance.configure_timecycle(sky.timecycle.keys);
    instance.configure_volumes(sky.timecycle.volumes);
    instance.set_observer({845,31,2277});
    if(instance.snapshot().active_volume_count==0)
        throw std::runtime_error("Night City north highway zone not active");
    instance.set_observer({845,31,2190});
    if(instance.snapshot().active_volume_count==0)
        throw std::runtime_error("Night City south highway zone not active");
    instance.set_observer({0,0,0});
    if(instance.snapshot().active_volume_count!=0)
        throw std::runtime_error("Night City weather leaks outside road");
    std::cout<<"PASS VFS: Night City TimeCycle XML loaded and spatially sampled\n";
    return 0;
 } catch(std::exception const& ex) {
    std::cerr<<"FAIL Night City VFS TimeCycle: "<<ex.what()<<"\n";
    return 1;
 }
}
