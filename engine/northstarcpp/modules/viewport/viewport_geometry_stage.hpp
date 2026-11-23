#pragma once
#include "viewport.hpp"
#include <unordered_map>
#include <unordered_set>
#include <string>
namespace northstarcpp::viewport_detail {
struct GeometryFrameSnapshot {
    // Component pointers borrow Scene storage and never survive its draw.
    std::unordered_map<std::uint64_t,SceneComponentBlob const*> visual_yaw_by_id;
    std::unordered_set<std::uint64_t> character_entities;
    std::unordered_set<std::uint64_t> visualized_pawns;
};
GeometryFrameSnapshot prepare_geometry_frame(Scene const& scene,
    bool physics_active, bool editor_mode,
    std::unordered_set<std::string> const& invalid_meshes);
struct FirstPersonVisual;
NorthStarRenderCube prepare_actor_transform(Scene const& scene,std::size_t index,
    PhysicsScene const* physics,
    std::unordered_map<std::uint64_t,SceneComponentBlob const*> const& visual_yaw_by_id,
    FirstPersonVisual const* view,CameraPose const* camera_pose);
} // namespace northstarcpp::viewport_detail
