#pragma once
#include <northstarcpp/skeleton.hpp>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace northstarcpp {
class AssetStore;

// Engine-wide VFS skeleton presets: an identity is not the same as an
// arbitrary mesh or animation's bone palette. Check compatibility separately.
struct SkeletonPreset {
    std::string id;
    std::string asset;
    std::string archetype;
    std::string source;
    // A planned preset remains enumerable but cannot be instantiated.
    bool available = true;
    bool source_hierarchy_verified = false;
    bool source_bind_pose_verified = false;
    bool mesh_skin_binding_verified = false;
    bool gpu_skinning_verified = false;
};

class SkeletonRegistry final {
public:
    // Strictly parse a VFS catalog; duplicates/unsafe resource paths fail.
    static SkeletonRegistry from_assets(AssetStore const& assets,
        std::string const& catalog="characters/skeleton_registry.json");
    SkeletonPreset const* find(std::string_view id) const noexcept;
    std::vector<SkeletonPreset> const& entries() const noexcept { return entries_; }
    // Uses the existing engine YMT loader and its hierarchy/bind validator.
    Skeleton instantiate(AssetStore const& assets,std::string_view id) const;
private:
    std::vector<SkeletonPreset> entries_;
};
}
