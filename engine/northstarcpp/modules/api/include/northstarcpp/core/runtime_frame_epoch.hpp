// NorthStarCpp — immutable frame identity for asynchronous staging and
// fixed-tick publication. Never infer one subsystem's generation from another.
#pragma once
#include <northstarcpp/core/world_origin.hpp>
#include <cstdint>

namespace northstarcpp::core {
struct RuntimeFrameEpoch final {
    math::WorldOriginSnapshot origin{};
    u64 scene_generation=0;   // SceneWorld residency / authored scene revision
    u64 asset_generation=0;   // AssetStore / VFS mount generation
    u64 fixed_tick=0;         // physics simulation step
};
enum class EpochRequirement : std::uint8_t {
    spatial,  // scene generation and floating-origin coordinates
    assets,   // VFS / AssetStore generation
    full      // all generations including fixed simulation tick
};
inline bool same_origin(math::WorldOriginSnapshot const& a,
                        math::WorldOriginSnapshot const& b) noexcept {
    return a.revision==b.revision &&
           a.position.x==b.position.x && a.position.y==b.position.y &&
           a.position.z==b.position.z;
}
inline bool compatible_epoch(RuntimeFrameEpoch const& produced,
                             RuntimeFrameEpoch const& current,
                             EpochRequirement requirement) noexcept {
    if(requirement==EpochRequirement::assets)
        return produced.asset_generation==current.asset_generation;
    if(!same_origin(produced.origin,current.origin) ||
       produced.scene_generation!=current.scene_generation)
        return false;
    if(requirement==EpochRequirement::spatial)return true;
    return produced.asset_generation==current.asset_generation &&
           produced.fixed_tick==current.fixed_tick;
}
} // namespace northstarcpp::core
