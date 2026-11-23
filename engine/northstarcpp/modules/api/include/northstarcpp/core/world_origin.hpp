// NorthStarCpp — authoritative world-origin epoch for a scene.
// The application must translate ECS/physics/render state at a fixed-step
// barrier BEFORE publishing a new origin. Publishing alone does not rebase it.
#pragma once
#include <northstarcpp/core/world_space.hpp>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <limits>
#include <stdexcept>

namespace northstarcpp::math {
struct WorldOriginSnapshot final {
    WorldPosition position{};
    core::u64 revision=0;
};
class WorldOrigin final {
public:
    WorldOrigin()=default;
    explicit WorldOrigin(WorldPosition initial) : current_{initial,0} {
        if(!finite(initial))throw std::invalid_argument("Non-finite initial origin");
    }
    WorldOrigin(WorldOrigin const&)=delete;
    WorldOrigin& operator=(WorldOrigin const&)=delete;
    WorldOriginSnapshot snapshot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return current_;
    }
    // Intended for coordinator *after* all participating systems acknowledge
    // their synchronized translation. The expected generation prevents stale
    // frame snapshots from silently changing the coordinate frame.
    std::optional<WorldOriginSnapshot> publish_rebased(
        WorldPosition next,core::u64 expected_revision) {
        WriteScope write(*this);
        if(!write.acquired())return std::nullopt;
        return publish(next,expected_revision);
    }
private:
    friend class WorldRebaseCoordinator;

    // Hold the publication gate across participant callbacks while allowing
    // those callbacks to read the last committed snapshot.
    class WriteScope final {
    public:
        explicit WriteScope(WorldOrigin& origin) noexcept
            : origin_(origin),
              acquired_(!origin_.write_in_progress_.test_and_set(std::memory_order_acquire)) {}
        ~WriteScope() {
            if(acquired_)origin_.write_in_progress_.clear(std::memory_order_release);
        }
        WriteScope(WriteScope const&)=delete;
        WriteScope& operator=(WriteScope const&)=delete;
        bool acquired() const noexcept {return acquired_;}
    private:
        WorldOrigin& origin_;
        bool acquired_;
    };

    std::optional<WorldOriginSnapshot> publish(
        WorldPosition next,core::u64 expected_revision) {
        if(!finite(next))return std::nullopt;
        std::lock_guard<std::mutex> lock(mutex_);
        if(current_.revision!=expected_revision)return std::nullopt;
        if(current_.position.x==next.x&&current_.position.y==next.y&&
           current_.position.z==next.z)return current_;
        if(current_.revision==std::numeric_limits<core::u64>::max())
            return std::nullopt;
        current_.position=next;
        ++current_.revision;
        return current_;
    }
    std::atomic_flag write_in_progress_=ATOMIC_FLAG_INIT;
    mutable std::mutex mutex_;
    WorldOriginSnapshot current_{};
};
} // namespace northstarcpp::math
