// NorthStarCpp
// Author: Kayla Verner
#pragma once

#include <northstarcpp/shared_assets.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace northstarcpp {

class AssetStore;
struct FpsAudioClip;

enum class AssetPriority { background, normal, critical };

struct AssetStreamingStats {
    std::size_t queued = 0;
    std::size_t loading = 0;
    std::size_t resident = 0;
    std::size_t resident_bytes = 0;
    // Lifetime counters: independent of frame sampling and safe to display
    // in Streaming Profiler without triggering synchronous asset I/O.
    std::uint64_t submitted = 0;
    std::uint64_t deduplicated = 0;
    std::uint64_t cache_hits = 0;
    std::uint64_t promoted = 0;
    std::uint64_t completed = 0;
    std::uint64_t failed = 0;
    std::uint64_t rejected = 0;
    std::uint64_t abandoned = 0;
    std::uint64_t evicted = 0;
    std::size_t peak_loading = 0;
    std::uint64_t oldest_pending_ms = 0;
};

// A request keeps its decoded resource alive. Release it when no longer needed.
template<class T>
class AssetRequest {
public:
    AssetRequest() = default;
    explicit operator bool() const noexcept { return result.valid(); }
    bool stale() const noexcept { return generation && !generation->load(std::memory_order_relaxed); }
    // Keep only the tiny mount-generation token after CPU payload release.
    // GPU streaming uses this to reject resident resources from stale mounts.
    std::shared_ptr<std::atomic_bool const> generation_token() const noexcept {
        return generation;
    }
    bool ready() const
    {
        return result.valid() &&
            result.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    // Render/gameplay loop: polling never waits on disk/decode.
    // A completed failed request still propagates its exception.
    std::shared_ptr<T const> try_get() const
    {
        if (stale() || !ready()) return {};
        return get();
    }

    // Explicit blocking synchronization; do not call from frame loop.
    std::shared_ptr<T const> get() const
    {
        auto const& value = result.get();
        return std::shared_ptr<T const>(record, static_cast<T const*>(value.get()));
    }

private:
    friend class AssetStore;
    AssetRequest(std::shared_future<std::shared_ptr<void const>> completion,
                 std::shared_ptr<void const> pin, std::shared_ptr<std::atomic_bool const> epoch)
        : result(std::move(completion)), record(std::move(pin)), generation(std::move(epoch)) {}
    std::shared_future<std::shared_ptr<void const>> result;
    std::shared_ptr<void const> record;
    std::shared_ptr<std::atomic_bool const> generation;
};

enum class AssetZoneKind { drawable, material, texture, audio, bytes };

struct AssetZoneAsset {
    AssetZoneKind kind;
    std::string path;
};

struct AssetZone {
    std::array<float, 3> min{}, max{};
    std::vector<std::string> drawables;
    std::vector<AssetZoneAsset> assets;
};

std::vector<AssetZone> parse_asset_zones(std::string const& json);

// The store must outlive the zone set. update() changes requests without waiting for I/O.
class AssetZones {
public:
    AssetZones(AssetStore const& store, std::vector<AssetZone> zones, float prefetch_distance = 20.f);
    void update(std::array<float, 3> const& focus);
    void update(std::array<float, 3> const& focus, std::array<float, 3> const& lookahead);
    bool requested(AssetZoneKind kind, std::string const& path) const;
    AssetRequest<shared_assets::DrawableResources> find(std::string const& reference) const;
    // Diagnostics can wait for current zones. Keep this out of the frame loop.
    void wait() const;

private:
    using Key = std::pair<AssetZoneKind, std::string>;
    using Request = std::variant<AssetRequest<shared_assets::DrawableResources>,
        AssetRequest<shared_assets::Material>, AssetRequest<shared_assets::Texture>,
        AssetRequest<FpsAudioClip>, AssetRequest<std::vector<std::uint8_t>>>;
    struct Active {
        AssetPriority priority;
        Request request;
    };
    Request request_asset(Key const& key, AssetPriority priority) const;
    AssetStore const& assets;
    std::vector<AssetZone> zones;
    float prefetch;
    std::map<Key, Active> active;
};

} // namespace northstarcpp
