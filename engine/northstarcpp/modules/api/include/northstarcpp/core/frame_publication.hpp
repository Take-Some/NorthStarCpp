// NorthStarCpp: owner-thread frame publication at the World/Physics/Render boundary.
// No provider pointers, no GPU work, and no extra worker pool.  Publication
// proves spatial/VFS consistency, not physical GPU completion or live rebasing.
#pragma once
#include <northstarcpp/core/runtime_frame_epoch.hpp>
#include <optional>
#include <cstdint>

namespace northstarcpp::core {

enum class FramePublicationStatus : std::uint8_t {
    empty, ready, origin_changed, assets_changed,
    required_service_missing, stale, invalid
};

struct FramePublication final {
    RuntimeFrameEpoch epoch{};
    bool navigation_synchronized=false;
    bool physics_synchronized=false;
    // Deliberately no gpu_ready flag: current GPU residency is owned by
    // GpuAssetResidencyManager and checked through actual provider fences.
    std::uint64_t serial=0;
};

// Must be called on the SceneWorld owning game thread. The lifetime of a
// published snapshot ends at the next scene/asset mutation or frame reset.
class FramePublicationGate final {
public:
    void invalidate() noexcept {
        published_.reset();
        status_=FramePublicationStatus::empty;
    }
    bool publish(RuntimeFrameEpoch const& before,
                 RuntimeFrameEpoch const& after,
                 bool navigation_required,bool navigation_synchronized,
                 bool physics_required,bool physics_synchronized) noexcept {
        invalidate();
        if(!math::finite(before.origin.position) ||
           !math::finite(after.origin.position)) {
            status_=FramePublicationStatus::invalid;
            return false;
        }
        if(!same_origin(before.origin,after.origin)) {
            status_=FramePublicationStatus::origin_changed;
            return false;
        }
        if(before.asset_generation!=after.asset_generation) {
            status_=FramePublicationStatus::assets_changed;
            return false;
        }
        // Simulation tick cannot move while publishing one scene view.
        if(before.fixed_tick!=after.fixed_tick ||
           after.scene_generation<before.scene_generation) {
            status_=FramePublicationStatus::stale;
            return false;
        }
        if((navigation_required && !navigation_synchronized) ||
           (physics_required && !physics_synchronized)) {
            status_=FramePublicationStatus::required_service_missing;
            return false;
        }
        published_=FramePublication{after,navigation_synchronized,
                                    physics_synchronized,++next_serial_};
        status_=FramePublicationStatus::ready;
        return true;
    }
    // True only when all of the origin, scene, asset, and tick epochs agree.
    bool may_render(RuntimeFrameEpoch const& current) const noexcept {
        return published_ && status_==FramePublicationStatus::ready &&
            compatible_epoch(published_->epoch,current,EpochRequirement::full);
    }
    FramePublicationStatus status() const noexcept{return status_;}
    std::optional<FramePublication> const& snapshot() const noexcept {
        return published_;
    }
private:
    FramePublicationStatus status_=FramePublicationStatus::empty;
    std::optional<FramePublication> published_;
    std::uint64_t next_serial_=0;
};
} // namespace northstarcpp::core
