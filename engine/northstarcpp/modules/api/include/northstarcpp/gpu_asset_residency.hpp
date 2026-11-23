// NorthStarCpp - AssetStore to GPU residency scheduling.
// CPU futures never block the frame; provider records real GPU fences.
#pragma once
#include <northstarcpp/assets.hpp>
#include <northstarcpp/core/resource_lifecycle.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <vector>
namespace northstarcpp::gpu_streaming {
enum class Kind : std::uint8_t {texture,mesh,animation};
enum class Phase : std::uint8_t {queued,loading,decoded,uploading,resident,evicting,evicted,failed};
struct Key {
    Kind kind=Kind::texture;
    std::string path;
    bool operator==(Key const& b) const noexcept{return kind==b.kind&&path==b.path;}
};
using Bytes=std::vector<std::uint8_t>;
using Decoded=std::variant<
    std::monostate,
    std::shared_ptr<shared_assets::Texture const>,
    std::shared_ptr<shared_assets::DrawableResources const>,
    std::shared_ptr<Bytes const>>;
struct UploadTicket {
    std::uint64_t handle=0,bytes=0,transfer_fence=0;
};
struct Adapter {
    // submit copies source into provider-owned staging before returning.
    // All callbacks run on the render resource owner thread.
    std::function<std::uint64_t(Key const&,Decoded const&)> estimate;
    std::function<UploadTicket(Key const&,Decoded const&)> submit;
    std::function<std::uint64_t()> completed_transfer;
    std::function<std::uint64_t()> completed_render;
    std::function<void(Key const&,std::uint64_t)> destroy;
};
struct Budget {
    std::uint64_t gpu_bytes=512ull*1024*1024;
    std::uint64_t decode_bytes=64ull*1024*1024;
    std::uint64_t upload_bytes_per_frame=8ull*1024*1024;
    std::size_t uploads_per_frame=4;
};
struct Stats {
    std::size_t queued=0,loading=0,decoded=0,uploading=0,resident=0,evicting=0;
    std::uint64_t gpu_bytes=0,pending_release_bytes=0,decoded_bytes=0;
    std::uint64_t submitted=0,deduplicated=0,cpu_failed=0,gpu_failed=0;
    std::uint64_t cancelled=0,evicted=0,upload_bytes=0,frames=0;
};
struct Status {
    Phase phase=Phase::evicted;
    std::uint64_t handle=0,upload_fence=0,render_fence=0;
    std::string error;
    std::size_t owners=0;
};
class GpuAssetResidencyManager final {
public:
    // AssetStore and device must outlive manager.
    GpuAssetResidencyManager(AssetStore const&,Adapter,Budget={});
    ~GpuAssetResidencyManager();
    GpuAssetResidencyManager(GpuAssetResidencyManager const&)=delete;
    GpuAssetResidencyManager& operator=(GpuAssetResidencyManager const&)=delete;
    void acquire(Key,AssetPriority=AssetPriority::normal);
    void release(Key const&);
    void mark_used(Key const&,std::uint64_t render_fence);
    // Never waits on a CPU future or GPU fence.
    void tick();
    void set_budget(Budget);
    Status status(Key const&) const;
    // Reflect existing provider-owned upload/retirement state into the
    // shared cross-system handle. Neither submits new uploads nor frees GPU.
    // Invoke from the GPU resource-owner thread after tick() and on teardown.
    bool reconcile_lifecycle(Key const&,core::ResourceHandle,
                             core::ResourceLifecycleRegistry&) const;
    Stats stats() const noexcept;
    // Requires completed GPU fences (or throws with pending resources).
    void shutdown();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
