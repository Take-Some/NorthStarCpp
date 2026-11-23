// NEF8 v2 Scene ListFile index cache and asynchronous cell residency.
// Copyright (C) 2026 Kayla's Systems - Kayla Verner.
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace northstarcpp {
class AssetStore;
class SceneWorld;
namespace core { struct RuntimeFrameEpoch; }
namespace math { class WorldOrigin; }
namespace task_scheduler { class RuntimeTaskGraph; }

struct SceneChunkInfo {
    std::string cell;  // empty: persistent document and scene-level records
    std::uint64_t file_offset=0;
    std::uint32_t compressed_bytes=0;
    std::uint32_t expanded_bytes=0;
    std::uint32_t record_count=0;
};
struct SceneChunkRecord {
    std::uint16_t kind=0;
    std::uint16_t version=1;
    std::uint64_t entity_id=0;
    std::uint32_t ordinal=0;
    std::string bytes;
};
// Legacy one-shot filesystem indexed readers remain supported.
std::vector<SceneChunkInfo> index_scene_chunks(std::filesystem::path const& file);
std::vector<SceneChunkRecord> load_scene_chunk(
    std::filesystem::path const& file, std::string const& cell);

// Cache a validated NEF8 header/index and issue bounded, positioned reads.
// A VFS-backed reader requires AssetStore to outlive all outstanding calls.
class SceneChunkReader final {
public:
    explicit SceneChunkReader(std::filesystem::path file);
    SceneChunkReader(AssetStore const& assets, std::string virtual_path);
    std::vector<SceneChunkInfo> chunks() const;
    std::vector<SceneChunkRecord> load(std::string const& cell) const;
    bool native_range_reads() const noexcept;
private:
    friend class SceneCellAsyncResidency;
    struct Impl;
    struct PackedChunk;
    std::shared_ptr<PackedChunk> read_packed(std::string const& cell) const;
    static std::vector<SceneChunkRecord> decode_packed(PackedChunk const& packed);
    std::shared_ptr<Impl> impl_;
};

// Existing synchronous adapter. Does not instantiate ECS/physics resources.
class SceneCellDiskResidency final {
public:
    explicit SceneCellDiskResidency(std::filesystem::path file);
    void apply(SceneWorld const& world);
    bool loaded(std::string const& cell) const;
    std::vector<SceneChunkRecord> const* records(std::string const& cell) const;
    std::size_t resident_cell_count() const noexcept {return resident_.size();}
private:
    SceneChunkReader reader_;
    std::unordered_map<std::string,std::vector<SceneChunkRecord>> resident_;
};

// Nonblocking staged I/O driven by SceneWorld's currently desired cell set.
// Must be polled on the owning frame thread. Reads/decompression run in
// the shared task scheduler (bounded by max_in_flight and a byte target).
// Obsolete reads never publish, even if the cell becomes desired again
// before their result reaches the owning thread.
class SceneCellAsyncResidency final {
public:
    explicit SceneCellAsyncResidency(std::filesystem::path file,
                                     std::size_t max_in_flight=4);
    SceneCellAsyncResidency(AssetStore const& assets, std::string virtual_path,
                            std::size_t max_in_flight=4);
    ~SceneCellAsyncResidency();
    SceneCellAsyncResidency(SceneCellAsyncResidency&&) noexcept;
    SceneCellAsyncResidency& operator=(SceneCellAsyncResidency&&) noexcept;
    // The caller may bound *new* I/O tasks without suspending completion,
    // cancellation, eviction, root/chunk safety or existing in-flight reads.
    // At least one task must remain permitted for forward progress.
    void apply(SceneWorld const& world); // preserve previous C++ entrypoint
    void apply(SceneWorld const& world,std::size_t max_new_starts);
    std::size_t last_issued() const noexcept {return last_issued_;}
    std::size_t last_deferred() const noexcept {return last_deferred_;}
    bool loaded(std::string const& cell) const;
    bool has_chunk(std::string const& cell) const;
    std::vector<SceneChunkRecord> const* records(std::string const& cell) const;
    std::string error(std::string const& cell) const;
    std::size_t resident_cell_count() const noexcept {return resident_.size();}
    std::size_t pending_cell_count() const noexcept {return pending_.size();}
    std::size_t pending_bytes() const noexcept {return pending_bytes_;}
    std::size_t failed_cell_count() const noexcept {return errors_.size();}
    // Cells published or evicted by the latest poll.
    std::vector<std::string> const& changes() const noexcept {return changes_;}

private:
    struct ReadPayload;
    struct PendingRead {
        std::unique_ptr<task_scheduler::RuntimeTaskGraph> graph;
        std::shared_ptr<ReadPayload> payload;
        std::size_t bytes=0;
        bool obsolete=false;
    };
    void set_source(std::shared_ptr<SceneChunkReader> source);
    bool schedule(SceneChunkInfo const& info,core::RuntimeFrameEpoch const& epoch);
    void cancel_pending() noexcept;

    AssetStore const* assets_=nullptr; // Outlives all graphs and reads.
    std::string virtual_path_;
    std::uint64_t asset_generation_=0;
    std::shared_ptr<SceneChunkReader> source_;
    std::vector<SceneChunkInfo> available_;
    std::unordered_map<std::string,std::size_t> lookup_;
    std::unordered_map<std::string,std::vector<SceneChunkRecord>> resident_;
    std::unordered_map<std::string,PendingRead> pending_;
    std::unordered_map<std::string,std::string> errors_;
    std::vector<std::string> changes_;
    std::size_t max_in_flight_;
    std::size_t pending_bytes_ = 0;
    std::size_t last_issued_=0,last_deferred_=0;
    SceneWorld const* last_world_=nullptr;
    std::weak_ptr<math::WorldOrigin const> last_world_origin_;
    std::uint64_t last_generation_=0;
    bool settled_=false;
};
} // namespace northstarcpp
