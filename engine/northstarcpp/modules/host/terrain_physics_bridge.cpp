#include "terrain_physics_bridge.hpp"
#include <algorithm>
#include <northstarcpp/terrain_authoring.hpp>
#include <northstarcpp/physics_surface.hpp>
#include <set>
#include <stdexcept>
namespace northstarcpp {
TerrainPhysicsBridge::TerrainPhysicsBridge(world::TerrainConfig cfg,
    std::shared_ptr<const world::TerrainEditDocument> edits)
    :streamer_(cfg,edits),edits_(std::move(edits)),provider_(cfg,edits_){}
world::TerrainDelta TerrainPhysicsBridge::update(
    PhysicsScene& physics,world::Vec3d camera,world::Vec3d velocity) {
    if(!physics.supports_streamed_terrain())
        throw std::runtime_error("Selected physics provider lacks terrain streaming ABI");
    auto delta=streamer_.update(camera,velocity);
    apply_delta(physics,delta);
    return delta;
}
void TerrainPhysicsBridge::apply_delta(PhysicsScene& physics,
    world::TerrainDelta const& delta) {
    if(!physics.supports_streamed_terrain())
        throw std::runtime_error("Physics provider lacks streaming ABI");
    // Render LOD changes must NOT recook identical collision geometry.
    // A chunk present in both delta sets changed only its visual LOD:
    // keep its existing Jolt mesh and let the renderer replace its visuals.
    std::set<world::ChunkKey> arriving;
    for(auto const& part:delta.uploaded)arriving.insert(part.key);
    bool physics_changed=false;
    for(auto const& key:delta.evicted){
        if(arriving.count(key))continue;
        auto found=std::find(loaded_.begin(),loaded_.end(),key);
        if(found==loaded_.end())continue;
        physics.remove_terrain_chunk(key.x,key.z);
        loaded_.erase(found);
        physics_changed=true;
    }
    std::set<world::ChunkKey> geometry_dirty(delta.collision_dirty.begin(),
                                             delta.collision_dirty.end());
    for(auto const& part:delta.uploaded){
        const auto found=std::find(loaded_.begin(),loaded_.end(),part.key);
        const bool existing=found!=loaded_.end();
        if(existing && !geometry_dirty.count(part.key))
            continue; // LOD-only upload, collision remains unchanged
        if(part.collision.indices.empty()) {
            if(existing) {
                physics.remove_terrain_chunk(part.key.x,part.key.z);
                loaded_.erase(found);
                physics_changed=true;
            }
            continue;
        }
        std::vector<Vector3> vertices;
        vertices.reserve(part.collision.vertices.size());
        for(auto const& xyz:part.collision.vertices)
            vertices.push_back({xyz.x,xyz.y,xyz.z});
        std::vector<std::uint32_t> materials;
        if(edits_) {
            std::array<std::uint32_t,4> ids{};
            for(std::size_t i=0;i<4;++i)
                ids[i]=physics_surface::from_material_reference(edits_->materials()[i]);
            auto const& ix=part.collision.indices;
            materials.reserve(ix.size()/3);
            for(std::size_t i=0;i+2<ix.size();i+=3) {
                auto const& a=vertices.at(ix[i]);auto const& b=vertices.at(ix[i+1]);
                auto const& c=vertices.at(ix[i+2]);
                auto const local=provider_.world_to_local((double(a.x)+b.x+c.x)/3.,
                                                           (double(a.z)+b.z+c.z)/3.);
                auto const w=edits_->weights(local.x,local.z);
                materials.push_back(ids[std::max_element(w.begin(),w.end())-w.begin()]);
            }
        }
        physics.upsert_terrain_chunk(part.key.x,part.key.z,
                                    vertices,part.collision.indices,materials);
        if(!existing)loaded_.push_back(part.key);
        physics_changed=true;
    }
    if(physics_changed)physics.commit_streamed_terrain();
}
void TerrainPhysicsBridge::unload(PhysicsScene& physics){
    for(auto const& key:loaded_)
        physics.remove_terrain_chunk(key.x,key.z);
    if(!loaded_.empty())physics.commit_streamed_terrain();
    loaded_.clear();
    streamer_.clear();
}
}
