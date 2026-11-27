#include <northstarcpp/terrain_authoring.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace northstarcpp::world {

void TerrainEditDocument::import_heightmap_r16(
    std::vector<std::uint16_t> const& samples,double min_m,double max_m,
    std::function<double(double,double)> const& base) {
    if(!config_.finite || !base || !std::isfinite(min_m) ||
       !std::isfinite(max_m) || min_m>=max_m ||
       std::max(std::abs(min_m),std::abs(max_m))>10000)
        throw std::invalid_argument("Invalid Landscape R16 import settings");
    const auto width=std::uint64_t(config_.components_x)*config_.quads_per_axis+1;
    const auto height=std::uint64_t(config_.components_z)*config_.quads_per_axis+1;
    if(width*height>1000000 || samples.size()!=width*height)
        throw std::invalid_argument("R16 dimensions do not match finite Landscape samples");
    auto pending=std::map<Key,double>{};
    auto const step_m=step();
    auto const x0=-double(config_.components_x)*config_.width_m*.5;
    auto const z0=-double(config_.components_z)*config_.width_m*.5;
    for(std::uint64_t row=0;row<height;++row)
    for(std::uint64_t col=0;col<width;++col) {
        const double x=x0+col*step_m,z=z0+row*step_m;
        const double height_m=min_m+double(samples[row*width+col])*
                              ((max_m-min_m)/65535.);
        const double original=base(x,z);
        const double delta=height_m-original;
        if(!std::isfinite(original)||!std::isfinite(delta) ||
           std::abs(delta)>10000)
            throw std::invalid_argument("R16 generated non-finite or oversized terrain delta");
        if(std::abs(delta)>0.00001) {
            // Sparse edit grid uses integer terrain-local sample indices.
            Key key{static_cast<std::int32_t>(std::llround(x/step_m)),
                    static_cast<std::int32_t>(std::llround(z/step_m))};
            pending.emplace(key,delta);
        }
    }
    commit_samples(std::move(pending),splat_weights_);
}
std::vector<std::uint16_t> TerrainEditDocument::export_heightmap_r16(
    double min_m,double max_m,
    std::function<double(double,double)> const& base) const {
    if(!config_.finite || !base || !std::isfinite(min_m)||
       !std::isfinite(max_m)||min_m>=max_m)
        throw std::invalid_argument("Invalid Landscape R16 export settings");
    const auto width=std::uint64_t(config_.components_x)*config_.quads_per_axis+1;
    const auto height=std::uint64_t(config_.components_z)*config_.quads_per_axis+1;
    if(width*height>1000000)
        throw std::length_error("Landscape R16 exceeds bounded export resolution");
    std::vector<std::uint16_t> samples;
    samples.reserve(std::size_t(width*height));
    auto const step_m=step();
    auto const x0=-double(config_.components_x)*config_.width_m*.5;
    auto const z0=-double(config_.components_z)*config_.width_m*.5;
    for(std::uint64_t row=0;row<height;++row)
    for(std::uint64_t col=0;col<width;++col) {
        const double x=x0+col*step_m,z=z0+row*step_m;
        const double elevation=base(x,z)+height_delta(x,z);
        if(!std::isfinite(elevation))
            throw std::invalid_argument("Non-finite terrain sample during R16 export");
        const auto scaled=std::clamp((elevation-min_m)/(max_m-min_m),0.,1.);
        samples.push_back(std::uint16_t(std::lround(scaled*65535.)));
    }
    return samples;
}
TerrainHeightRegion TerrainEditDocument::copy_height_region(
    double x1,double z1,double x2,double z2,
    std::function<double(double,double)> const& base) const {
    if(!base)throw std::invalid_argument("Missing unedited terrain sampler");
    validate_coordinate(x1,z1);
    validate_coordinate(x2,z2);
    const double spacing=step();
    const auto first=cell(std::min(x1,x2)+spacing*.5,
                          std::min(z1,z2)+spacing*.5,spacing);
    const auto last=cell(std::max(x1,x2)+spacing*.5,
                         std::max(z1,z2)+spacing*.5,spacing);
    const auto width=std::int64_t(last.first)-first.first+1;
    const auto height=std::int64_t(last.second)-first.second+1;
    if(width>250000 || height>250000 || width*height>250000)
        throw std::length_error("Landscape region covers too many samples");
    TerrainHeightRegion result{first.first*spacing,first.second*spacing,spacing,
        std::uint32_t(width),std::uint32_t(height),{}};
    result.heights.reserve(std::size_t(width*height));
    for(std::int64_t row=0;row<height;++row)
    for(std::int64_t col=0;col<width;++col) {
        const double x=(first.first+col)*spacing,z=(first.second+row)*spacing;
        if(!contains_local(x,z)) {
            result.heights.push_back(std::nullopt);
            continue;
        }
        const double elevation=base(x,z)+height_delta(x,z);
        if(!std::isfinite(elevation))
            throw std::invalid_argument("Non-finite Landscape region sample");
        result.heights.push_back(elevation);
    }
    return result;
}

void TerrainEditDocument::paste_height_region(
    TerrainHeightRegion const& region,double min_x,double min_z,
    std::function<double(double,double)> const& base) {
    const double spacing=step();
    const auto count=std::uint64_t(region.width)*region.height;
    if(!base || !count || count>250000 || count!=region.heights.size() ||
       std::abs(region.spacing_m-spacing)>1.e-8 || !std::isfinite(region.spacing_m))
        throw std::invalid_argument("Invalid Landscape regions or incompatible sample spacing");
    const auto first=cell(min_x+spacing*.5,min_z+spacing*.5,spacing);
    const auto last=cell((first.first+double(region.width-1))*spacing+spacing*.5,
                         (first.second+double(region.height-1))*spacing+spacing*.5,spacing);
    auto pending=height_deltas_;
    for(std::int64_t iz=first.second;iz<=last.second;++iz)
    for(std::int64_t ix=first.first;ix<=last.first;++ix) {
        const auto row=std::size_t(iz-first.second),col=std::size_t(ix-first.first);
        const auto& height=region.heights[row*region.width+col];
        const double x=ix*spacing,z=iz*spacing;
        if(!height || !contains_local(x,z))continue;
        const double delta=*height-base(x,z);
        if(!std::isfinite(delta) || std::abs(delta)>10000.)
            throw std::out_of_range("Landscape region elevation outside supported range");
        const Key key{std::int32_t(ix),std::int32_t(iz)};
        if(std::abs(delta)<1.e-10)pending.erase(key);
        else {
            const auto prior=pending.find(key);
            if(prior==pending.end() || std::abs(prior->second-delta)>1.e-10)
                pending[key]=delta;
        }
    }
    if(pending.size()>1000000)
        throw std::length_error("Landscape region would exceed edit asset capacity");
    commit_samples(std::move(pending),splat_weights_);
}

TerrainDirtyRegion TerrainEditDocument::changed_from(
    TerrainEditDocument const& previous) const {
    if(config_.seed!=previous.config_.seed ||
       config_.width_m!=previous.config_.width_m ||
       config_.quads_per_axis!=previous.config_.quads_per_axis)
        throw std::invalid_argument("Cannot diff incompatible Landscape grids");
    TerrainDirtyRegion dirty;
    bool has_bounds=false;
    auto touch=[&](Key const& key) {
        double const x=double(key.first)*step(),z=double(key.second)*step();
        double const expand=step()*2.5;
        if(!has_bounds) {
            dirty.min_x=x-expand;dirty.max_x=x+expand;
            dirty.min_z=z-expand;dirty.max_z=z+expand;
            has_bounds=true;
        } else {
            dirty.min_x=std::min(dirty.min_x,x-expand);
            dirty.max_x=std::max(dirty.max_x,x+expand);
            dirty.min_z=std::min(dirty.min_z,z-expand);
            dirty.max_z=std::max(dirty.max_z,z+expand);
        }
    };
    auto compare = [&](auto const& current, auto const& previous_samples, bool& changed) {
        auto now = current.begin();
        auto old = previous_samples.begin();
        while (now != current.end() || old != previous_samples.end()) {
            if (old == previous_samples.end() ||
                (now != current.end() && now->first < old->first)) {
                touch(now->first);
                ++now;
            } else if (now == current.end() || old->first < now->first) {
                touch(old->first);
                ++old;
            } else {
                if (now->second != old->second) {
                    touch(now->first);
                    changed = true;
                }
                ++now;
                ++old;
                continue;
            }
            changed = true;
        }
    };
    compare(height_deltas_, previous.height_deltas_, dirty.heights);
    compare(visibility_, previous.visibility_, dirty.heights);
    compare(offsets_, previous.offsets_, dirty.heights);
    compare(splat_weights_, previous.splat_weights_, dirty.weights);
    if(materials_!=previous.materials_) {
        dirty.weights=true;dirty.all=true;
    }
    auto const sameFoliage=[&] {
        if(foliage_species_!=previous.foliage_species_ ||
           foliage_.size()!=previous.foliage_.size())return false;
        for(std::size_t i=0;i<foliage_.size();++i) {
            auto const& a=foliage_[i];
            auto const& b=previous.foliage_[i];
            if(a.id!=b.id||a.species!=b.species||a.x!=b.x||
               a.z!=b.z||a.yaw!=b.yaw||a.scale!=b.scale)return false;
        }
        return true;
    };
    dirty.foliage=!sameFoliage();
    dirty.topology=disabled_components_!=previous.disabled_components_;
    return dirty;
}
} // namespace northstarcpp::world
