// Cached source geometry/material evidence; never emit from a name alone.
#pragma once
#include <northstarcpp/assets.hpp>
#include <northstarcpp/foliage_canopy_evidence.hpp>
#include <map>
#include <optional>
#include <string>
namespace northstarcpp::acoustics {
class FoliageCanopyRuntime {
public:
    void begin_frame(unsigned budget=2) noexcept {
        remaining_=budget;++frame_;
    }
    void reset() noexcept {cache_.clear();remaining_=0;frame_=0;}
    bool verified(AssetStore const* assets,std::string const& source) {
        if(!assets)return false;
        std::string const path=source.substr(0,source.find('@'));
        if(path.empty()||path.size()>1024)return false;
        if(auto const it=cache_.find(path);it!=cache_.end()) {
            if(it->second.verified)return true;
            // Streaming and material hot-reload can resolve absent assets.
            // Retry a failed proof periodically, never every render frame.
            if(frame_<it->second.retry_after)return false;
        }
        if(!remaining_)return false;
        --remaining_;
        bool found=false;
        try {
            auto const drawables=shared_assets::load_drawables(*assets,path);
            found=contains_canopy_geometry(drawables,[&](std::string const& ref)
                ->std::optional<MaterialDefinition>{
                try{return load_material_definition(*assets,ref);}
                catch(...){return std::nullopt;}
            });
        }catch(...) {found=false;}
        cache_.insert_or_assign(path,Entry{found,frame_+180});
        return found;
    }
    std::size_t cached_count() const noexcept{return cache_.size();}
private:
    struct Entry { bool verified=false; std::uint64_t retry_after=0; };
    unsigned remaining_=0;
    std::uint64_t frame_=0;
    std::map<std::string,Entry> cache_;
};
}
