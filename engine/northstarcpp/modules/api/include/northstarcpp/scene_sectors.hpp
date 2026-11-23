// NorthStarCpp multi-file WorldPartition index, separate from NEF8 cell ABI.
#pragma once
#include <northstarcpp/scene.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace northstarcpp {
class AssetStore;

// Persistent index only. Each source is a separate existing NEF8-v2 .nscn.
// Entry 0 is the persistent/global chunk (empty cell). Sector cell names are
// unique across the entire world; relative source paths never escape the mount.
struct SceneSectorEntry {
    std::string cell;
    std::string source;
    Vector3 minimum{0.f,0.f,0.f}, maximum{0.f,0.f,0.f};
    bool always_loaded=false;
    std::uint64_t file_offset=0;
    std::uint32_t compressed_bytes=0, expanded_bytes=0, record_count=0;
};
struct SceneSectorManifest {
    std::vector<SceneSectorEntry> entries;
};

std::string serialize_scene_sector_manifest(SceneSectorManifest const& manifest);
SceneSectorManifest parse_scene_sector_manifest(std::string_view bytes);
SceneSectorManifest load_scene_sector_manifest(std::filesystem::path const& file);
SceneSectorManifest load_scene_sector_manifest(AssetStore const& assets,
                                               std::string const& virtual_path);
void save_scene_sector_manifest(SceneSectorManifest const& manifest,
                                std::filesystem::path const& file);
// Load only the persistent/global document. Sectors remain lazy.
Scene load_partitioned_scene_root(std::filesystem::path const& world_index);
Scene load_partitioned_scene_root(AssetStore const& assets,
                                  std::string const& virtual_index);

// Construct a verified index from independent NEF8 scene files. Entry 0 must
// designate the persistent root, other entries must name exactly one cell.
SceneSectorManifest index_scene_sector_files(
    std::filesystem::path const& manifest_file,
    std::vector<SceneSectorEntry> entries);

// Authoring-side migration of a *bounded* legacy scene into atomic individual
// cells. Existing scenes and NEF8 v2 files remain readable without migration.
// The manifest is published only after all sector files are written/verified.
SceneSectorManifest save_partitioned_scene(Scene const& scene,
                                            std::filesystem::path const& manifest_file);

// BVH over sector bounding boxes, built once (O(N log N) expected).
// Query does not scan every authored sector and returns stable manifest indices.
class SceneSectorSpatialIndex {
public:
    explicit SceneSectorSpatialIndex(SceneSectorManifest const& manifest);
    // In-memory SceneWorld cell bounds; results are zero-based Scene::cells IDs.
    explicit SceneSectorSpatialIndex(std::vector<SceneCell> const& cells);
    // Appends candidates to a caller-owned buffer; no per-query heap scratch.
    void query_sphere_into(Vector3 center,float radius,
                           std::vector<std::size_t>& results) const;
    std::vector<std::size_t> query_sphere(Vector3 center,float radius) const;
    std::size_t sector_count() const noexcept { return indices_.size(); }
private:
    struct Node {
        Vector3 minimum{0,0,0},maximum{0,0,0};
        std::size_t begin=0,count=0;
        std::size_t left=0,right=0;
    };
    std::vector<Node> nodes_;
    std::vector<std::size_t> indices_;
    std::vector<SceneSectorEntry> entries_;
    std::size_t build(std::size_t begin,std::size_t end);
};
} // namespace northstarcpp
