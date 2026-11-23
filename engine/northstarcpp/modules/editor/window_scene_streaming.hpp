#pragma once

#include <northstarcpp/assets.hpp>
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/scene_navigation_cells.hpp>
#include <northstarcpp/scene_world.hpp>
#include <northstarcpp/core/frame_publication.hpp>
#include <northstarcpp/core/resource_lifecycle.hpp>
#include "../host/stream_budgeter.hpp"
#include "window_scene_prefetch_plan.hpp"

#include <array>
#include <filesystem>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <variant>

namespace northstarcpp {
class PhysicsScene;

namespace window_detail {

bool same_asset_directory(std::filesystem::path const& a,std::filesystem::path const& b);

struct SceneStreamingPaths {
    std::filesystem::path const& scene;
    std::filesystem::path const& archive;
    std::filesystem::path const& archive_data;
    std::filesystem::path const& shared_assets;
};

struct WindowStreamingStats {
    std::size_t pending_chunks=0, decoded_chunks=0, failed_chunks=0, pending_chunk_bytes=0;
    std::size_t requests=0, resolved=0, failed=0, navigation_cells=0;
    std::size_t prefetch_started=0,prefetch_deferred=0,resident_asset_bytes=0;
    std::size_t chunk_decode_started=0,chunk_decode_deferred=0;
    std::size_t visible_objects=0,resident_objects=0;
};

class WindowSceneStreaming {
public:
    void rebuild(Scene snapshot,SceneStreamingPaths const& paths,bool read_saved_chunks);
    void update(Scene const& authored,Vector3 position,std::string const& room,
                float seconds,PhysicsScene* physics);

    SceneWorld* world() const noexcept { return world_.get(); }
    AssetManager const* assets() const noexcept { return assets_.get(); }
    WindowStreamingStats stats() const;
    std::optional<core::ResourceHandle> cell_resource(std::string const& cell) const {
        auto it=cell_resources_.find(cell);
        if(it==cell_resources_.end())return std::nullopt;
        return it->second;
    }
    core::ResourceReadiness const* cell_resource_state(
        core::ResourceHandle h) const noexcept {return resource_registry_.get(h);}
    // Authoritative game-thread scene snapshot for the current render frame.
    // GPU resource/fence readiness remains the renderer's responsibility.
    bool frame_ready_for_render(core::u64 current_fixed_tick=0) const noexcept {
        if(!world_)return true;
        return frame_publication_.may_render(world_->frame_epoch(
            current_fixed_tick,assets_?assets_->mount_generation():0));
    }
    core::FramePublicationStatus frame_publication_status() const noexcept {
        return frame_publication_.status();
    }
    std::optional<Vector3> lookahead() const noexcept { return lookahead_; }
    streaming::BudgetDecision frame_budget() const noexcept {return frame_budget_;}
    void set_render_frame_interval(float raw_ms) noexcept {
        frame_interval_ms_=std::isfinite(raw_ms)&&raw_ms>=0.f?
            std::min(raw_ms,10000.f):0.f;
    }

private:
    void mount_assets(SceneStreamingPaths const& paths);
    void prefetch_assets();
    void clear_asset_requests();
    void reset_cell_resources() noexcept;
    void reconcile_cell_resources(bool physics_synchronized);
    using Prefetch=std::variant<AssetRequest<std::vector<std::uint8_t>>,
        AssetRequest<shared_assets::DrawableResources>>;
    struct AssetRequestEntry {
        Prefetch request;
        AssetPriority priority;
        bool completed=false;
    };
    std::unique_ptr<SceneWorld> world_;
    std::unique_ptr<SceneNavigationCells> navigation_;
    std::unique_ptr<AssetManager> assets_;
    // Destroy pending range reads and requests before their VFS.
    std::unique_ptr<SceneCellAsyncResidency> residency_;
    std::array<std::filesystem::path,4> asset_sources_;
    std::map<std::string,AssetRequestEntry,std::less<>> requests_;
    std::set<std::string,std::less<>> failed_;
    // Lightweight successful prefetch markers: do not pin the decoded
    // payload of every visible object indefinitely in the CPU LRU.
    std::set<std::string,std::less<>> completed_;
    ScenePrefetchPlan prefetch_plan_{};
    // Set at scene rebuild: native YDR/YDD assets already have a dedicated
    // per-project decoder and must not be scheduled twice through AssetManager.
    bool native_model_only_prefetch_=false;
    Vector3 previous_{0.f,0.f,0.f};
    bool previous_valid_=false;
    std::optional<Vector3> lookahead_;
    streaming::StreamBudgeter budgeter_{};
    float frame_interval_ms_=0.f;
    streaming::BudgetDecision frame_budget_{};
    std::size_t prefetch_started_=0,prefetch_deferred_=0;
    core::FramePublicationGate frame_publication_{};
    core::ResourceLifecycleRegistry resource_registry_{};
    std::map<std::string,core::ResourceHandle,std::less<>> cell_resources_;
    std::uint64_t cell_asset_generation_=0;
    bool cell_physics_synchronized_last_=false;
};

} // namespace window_detail
} // namespace northstarcpp
