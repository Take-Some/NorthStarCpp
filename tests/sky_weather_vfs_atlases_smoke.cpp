// Isolated baseline for weather atlas files and VFS/Renderer V2 format.
// This fixture deliberately does not instantiate FpsWeaponEffects, since
// a stale mixed-build runtime archive may use the previous EngineVfxSystem ABI.
#include "viewport_weapon_fx_sprites.hpp"
#include <northstarcpp/assets.hpp>
#include <filesystem>
#include <cstring>
#include <cstdio>
#include <stdexcept>
#include <array>
int main(){
    try{
        using namespace northstarcpp;
        AssetStore assets;
        assets.mount_shared_assets(
            std::filesystem::path(__FILE__).parent_path().parent_path()/
            "engine/northstarcpp/resources/sharedAssets");
        auto const& all=viewport_detail::firearm_sprite_atlases(&assets);
        const std::array<char const*,7> files{
            "rain_streak","snow_crystal","rain_splash",
            "puddle_ripple","fog_wisp","wet_surface","snow_ground"};
        for(std::size_t i=0;i<files.size();++i) {
            auto const path=std::string("textures/vfx/weather/")+
                files[i]+".rgba8";
            auto const bytes=assets.read(path);
            if(bytes.size()!=all[i+7].size() ||
               std::memcmp(bytes.data(),all[i+7].data(),bytes.size())!=0)
                throw std::runtime_error("Weather atlas does not match VFS");
        }
        std::puts("PASS Weather VFS: 7/7 original sprite atlases match renderer");
        return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"FAIL Weather VFS: %s\n",e.what());
        return 1;
    }
}
