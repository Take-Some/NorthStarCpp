#include "../engine/northstarcpp/modules/editor/qt_content_browser_thumbnails.hpp"
#include <northstarcpp/editor_asset_catalog.hpp>
#include <QImage>
#include <filesystem>
#include <iostream>
#include <stdexcept>
using northstarcpp::editor::AssetKind;
using northstarcpp::editor::browser_internal::engineThumbnail;
int main(int argc,char** argv) {
    try {
        if(argc!=2)throw std::invalid_argument("Usage: sharedAssetRoot");
        QImage thumb=engineThumbnail(std::filesystem::u8path(argv[1]),
            "vehicles/scout_01.nvehicle",AssetKind::vehicle);
        if(thumb.isNull() || thumb.width()<128 || thumb.height()<128)
            throw std::runtime_error("Scout .nvehicle thumbnail is empty");
        unsigned content=0;
        for(int y=0;y<thumb.height();y+=8)
            for(int x=0;x<thumb.width();x+=8)
                if(thumb.pixelColor(x,y).alpha()>0)++content;
        if(content<8)
            throw std::runtime_error("Vehicle thumbnail has no rendered geometry");
        std::cout<<"PASS: .nvehicle Content Browser thumbnail "
                 <<thumb.width()<<"x"<<thumb.height()
                 <<", visible pixels="<<content<<"\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"FAIL vehicle thumbnail: "<<e.what()<<"\n";
        return 1;
    }
}
