// NorthStarCpp
// Copyright (c) 2026 Kayla's Systems - Kayla Verner.
#include "scene_spatial_math.hpp"

namespace northstarcpp {
using namespace scene_spatial_detail;
namespace {

bool ordered(Vector3 const& a, Vector3 const& b)
{
    return a.x <= b.x && a.y <= b.y && a.z <= b.z;
}

bool box_overlaps(Vector3 a_min, Vector3 a_max, Vector3 b_min, Vector3 b_max)
{
    return a_min.x <= b_max.x && a_max.x >= b_min.x &&
        a_min.y <= b_max.y && a_max.y >= b_min.y &&
        a_min.z <= b_max.z && a_max.z >= b_min.z;
}

Vector3 subtract(Vector3 a, Vector3 b)
{
    return {a.x-b.x,a.y-b.y,a.z-b.z};
}

} // namespace

std::size_t SceneSpatialIndex::Hash::operator()(CellKey const& key) const
{
    auto const a=static_cast<std::uint32_t>(key.x);
    auto const b=static_cast<std::uint32_t>(key.z);
    return (static_cast<std::size_t>(a)*0x9e3779b185ebca87ull) ^
           (static_cast<std::size_t>(b)*0xc2b2ae3d27d4eb4full);
}

SceneSpatialIndex::SceneSpatialIndex(Scene const& scene, float grid_size)
    : grid_size_(grid_size)
{
    validate_scene(scene);
    if (!std::isfinite(grid_size) || grid_size < 1.f || grid_size > 100000.f)
        throw std::invalid_argument("Scene spatial cell width is invalid");
    objects_.reserve(scene.objects.size());
    cells_.reserve(scene.objects.size());
    object_cells_.reserve(scene.objects.size());
    object_slots_.reserve(scene.objects.size());
    staged_cells_.reserve(scene.objects.size());
    for (std::size_t i=0;i<scene.objects.size();++i) {
        auto const& object=scene.objects[i];
        float const half=extent(object);
        objects_.push_back({object.node.id,object.position,half});
        CellKey key{grid_coord(object.position.x,grid_size_),
                    grid_coord(object.position.z,grid_size_)};
        object_cells_.push_back(key);
        auto& bucket=cells_[key];
        object_slots_.push_back(bucket.size());
        bucket.push_back(i);
        maximum_extent_ = std::max(maximum_extent_,half);
    }
}

void SceneSpatialIndex::update_dynamic_positions(Scene const& live_scene)
{
    if (live_scene.objects.size()!=objects_.size())
        throw std::invalid_argument("Live scene entity count differs from authored scene");
    staged_cells_.clear();
    // Validate the entire update before changing any bucket. Invalid or
    // reordered runtime data must not corrupt the spatial index.
    for (std::size_t i=0;i<objects_.size();++i) {
        auto const& live=live_scene.objects[i];
        if (objects_[i].id != live.node.id)
            throw std::invalid_argument("Live scene stable ID ordering changed");
        if (!finite(live.position) ||
            std::max({std::abs(live.position.x),std::abs(live.position.y),
                      std::abs(live.position.z)})>1000000.f)
            throw std::invalid_argument("Live scene position exceeds world bounds");
        staged_cells_.push_back({grid_coord(live.position.x,grid_size_),
                           grid_coord(live.position.z,grid_size_)});
    }
    for (std::size_t i=0;i<objects_.size();++i) {
        auto const& next=staged_cells_[i];
        auto const& previous=object_cells_[i];
        if (!(next==previous)) {
            // Allocate destination before modifying the source bucket.
            auto& destination=cells_[next];
            auto const new_slot=destination.size();
            destination.push_back(i);
            auto bucket=cells_.find(previous);
            if (bucket!=cells_.end()) {
                auto& indices=bucket->second;
                auto const slot=object_slots_[i];
                auto const moved=indices.back();
                indices[slot]=moved;
                object_slots_[moved]=slot;
                indices.pop_back();
                if (indices.empty()) cells_.erase(bucket);
            }
            object_slots_[i]=new_slot;
            object_cells_[i]=next;
        }
        objects_[i].position=live_scene.objects[i].position;
    }
}

std::vector<std::size_t> SceneSpatialIndex::query_box(Vector3 minimum, Vector3 maximum) const
{
    if (!finite(minimum) || !finite(maximum) || !ordered(minimum,maximum))
        throw std::invalid_argument("Invalid scene bounding box query");
    std::vector<std::size_t> result;
    auto matches=[&](std::size_t index) {
        auto const& object=objects_[index];
        auto const half=object.half_extent;
        auto const pad=Vector3{half,half,half};
        if (box_overlaps(minimum,maximum,subtract(object.position,pad),
                          add(object.position,pad)))
            result.push_back(index);
    };
    auto const low_x=grid_coord(minimum.x-maximum_extent_,grid_size_);
    auto const high_x=grid_coord(maximum.x+maximum_extent_,grid_size_);
    auto const low_z=grid_coord(minimum.z-maximum_extent_,grid_size_);
    auto const high_z=grid_coord(maximum.z+maximum_extent_,grid_size_);
    auto const width = static_cast<std::int64_t>(high_x) - low_x + 1;
    auto const depth = static_cast<std::int64_t>(high_z) - low_z + 1;
    auto const probe_budget = static_cast<std::int64_t>(cells_.size()) * 4 + 32;
    if (width > probe_budget / depth) {
        for (std::size_t i=0;i<objects_.size();++i) matches(i);
        return result; // The full scan already visits indices in ascending order.
    } else {
        for (int64_t x=low_x;x<=high_x;++x)
            for (int64_t z=low_z;z<=high_z;++z) {
                auto const bucket=cells_.find({static_cast<int>(x),static_cast<int>(z)});
                if (bucket!=cells_.end())
                    for (auto idx:bucket->second) matches(idx);
            }
    }
    std::sort(result.begin(),result.end());
    return result;
}

std::vector<std::size_t> SceneSpatialIndex::query_sphere(Vector3 center, float radius) const
{
    if (!finite(center) || !std::isfinite(radius) || radius < 0.f ||
        radius > 1000000.f)
        throw std::invalid_argument("Invalid scene sphere query");
    auto const r=Vector3{radius,radius,radius};
    auto candidates=query_box(subtract(center,r),add(center,r));
    candidates.erase(std::remove_if(candidates.begin(),candidates.end(),
        [&](std::size_t index) {
            auto const& object=objects_[index];
            auto const half=object.half_extent;
            auto const pad=Vector3{half,half,half};
            return box_distance_sq(center,subtract(object.position,pad),
                                    add(object.position,pad)) > radius*radius;
        }),candidates.end());
    return candidates;
}

} // namespace northstarcpp
