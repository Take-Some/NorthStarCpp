// End-to-end multiple NSP mount discovery via the real AssetStore.
#include <northstarcpp/assets.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
namespace fs=std::filesystem;
static void verify(bool yes,char const* msg) {
    if(!yes)throw std::runtime_error(msg);
}
static std::string text_asset(northstarcpp::AssetStore const& assets,std::string const& key) {
    auto bytes=assets.read(key);
    return {bytes.begin(),bytes.end()};
}
int main(int argc,char** argv) {
    if(argc!=2 && argc!=3)return 2;
    try {
        if(argc==2) {
            northstarcpp::AssetStore assets;
            assets.mount_runtime_archives(fs::u8path(argv[1]));
            for(auto const* name : {
                    "audio/footsteps/dirt.nac",
                    "materials/foliage/grass_patch.ymat",
                    "models/skydome.ydd",
                    "icons/assetBrowser/animFile.png",
                    "api/assets/assets.js"}) {
                verify(assets.size(name)>0,"Missing real NSP group asset");
                verify(!assets.read(name).empty(),"Real NSP group read failed");
            }
            verify(assets.mount_stats().nsp_mounts==5,
                   "Legacy NSP duplicated or grouped NSP missing");
            std::cout<<"real five-pack NSP VFS mount/read: PASS\n";
            return 0;
        }
        northstarcpp::AssetStore assets;
        assets.mount_runtime_archives(fs::u8path(argv[1]));
        verify(text_asset(assets,"data/pack_order.txt")=="last",
               "Additional NSP pack precedence is incorrect");
        verify(assets.size("models/skydome.ydd")>0,
               "NSP models pack is missing");
        verify(assets.size("audio/test.nac")>0,"NSP audio pack is missing");
        verify(assets.size("textures/test.ytd")>0,"NSP textures pack is missing");
        verify(assets.size("ui/test.nui")>0,"NSP system pack is missing");
        verify(assets.size("api/test.js")>0,"NSP API pack is missing");
        assets.mount_directory("",fs::u8path(argv[2]),100);
        verify(text_asset(assets,"data/pack_order.txt")=="project",
               "Project override did not win");
        std::cout<<"multi-NSP discovery and project override: PASS\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<error.what()<<"\n";
        return 1;
    }
}
