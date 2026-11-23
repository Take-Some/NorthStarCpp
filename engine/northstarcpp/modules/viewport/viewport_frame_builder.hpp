#pragma once
// Per-Viewport component index for one frame. No renderer/provider types.
#include <northstarcpp/scene.hpp>
#include <cstdint>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace northstarcpp::viewport_detail {

struct FirstPersonVisual {
    float forward=.55f, drop=.98f, arm_pitch=55.f, right=0.f;
    bool full_body=false;
    bool aim_down_sights=false;
    bool weapon_reload=false;
    float recoil_back=0.f, recoil_arm=0.f;
};

// The same skeletal actor can keep its full body in hip-fire, while ADS
// isolates the original skinned forearms and hands so head/torso triangles
// cannot hide the weapon behind the player's own camera.
inline bool first_person_arms_only(FirstPersonVisual const& view) noexcept {
    return !view.full_body || view.aim_down_sights || view.weapon_reload;
}
// A weapon-grip IK target is never permission to drop torso geometry.
inline bool isolate_first_person_arms(bool first_person_camera,
    FirstPersonVisual const* view,bool authored_arms_layer) noexcept {
    return authored_arms_layer ||
        (first_person_camera && view && first_person_arms_only(*view));
}

// Resolve two-hand weapon IK in the actor's actual world heading, never
// in the orbit camera heading. First person is the sole exception: the
// hands and sights track the camera. The native mesh basis is already
// encoded in mesh_world; do not invert the YDD's skeleton basis twice.
inline float grip_facing_yaw(bool first_person_camera,float camera_yaw,
    math::float4x4 const& mesh_world) noexcept {
    if(first_person_camera)return camera_yaw;
    auto const forward=mesh_world.transform_direction({0.f,0.f,1.f});
    const float length=std::hypot(forward.x,forward.z);
    if(!std::isfinite(length)||length<=1.e-5f)return camera_yaw;
    return std::atan2(forward.x,forward.z);
}

template<class T> class FrameLookup {
    struct Slot { T value{}; std::uint64_t epoch=0; };
    std::unordered_map<std::uint64_t,Slot> entries_;
public:
    void set(std::uint64_t key,T value,std::uint64_t epoch) {
        auto [it,added]=entries_.try_emplace(key);
        it->second.value=std::move(value);
        it->second.epoch=epoch;
    }
    bool contains(std::uint64_t key,std::uint64_t epoch) const {
        return find(key,epoch)!=nullptr;
    }
    T const* find(std::uint64_t key,std::uint64_t epoch) const {
        auto it=entries_.find(key);
        return it!=entries_.end() && it->second.epoch==epoch ?
            &it->second.value : nullptr;
    }
    void trim(std::size_t active_bound) {
        if(entries_.size()>active_bound)entries_.clear();
    }
    void reset() {entries_.clear();}
    std::size_t retained_entries() const {return entries_.size();}
};

class ViewportFrameBuilder {
public:
    void prepare(Scene const& scene,bool world_surfaces_ready,
                 bool first_person_camera);
    void reset_project();
    bool is_active(std::uint64_t id) const {return active_.contains(id,epoch_);}
    std::string const* material(std::uint64_t id) const {
        auto found=materials_.find(id,epoch_);
        return found?*found:nullptr;
    }
    SceneComponentBlob const* procedural(std::uint64_t id) const {
        auto found=procedural_.find(id,epoch_);
        return found?*found:nullptr;
    }
    std::uint32_t const* surface(std::uint64_t id) const {
        return surfaces_.find(id,epoch_);
    }
    FirstPersonVisual const* first_person(std::uint64_t id) const {
        return visual_modes_.find(id,epoch_);
    }
    std::string_view weapon_grip(std::uint64_t id) const {
        auto const* profile = grip_presets_.find(id, epoch_);
        return profile ? *profile : std::string_view("pistol");
    }
    bool has_materials() const {return has_materials_;}
    std::size_t retained_material_slots() const {
        return materials_.retained_entries();
    }
private:
    std::uint64_t epoch_=0;
    bool has_materials_=false;
    FrameLookup<std::uint8_t> active_;
    // Non-owning views/pointers: only used before this frame's Scene is released.
    FrameLookup<std::string const*> materials_;
    FrameLookup<SceneComponentBlob const*> procedural_;
    FrameLookup<std::uint32_t> surfaces_;
    FrameLookup<FirstPersonVisual> visual_modes_;
    FrameLookup<std::string_view> grip_presets_;
};
} // namespace northstarcpp::viewport_detail
