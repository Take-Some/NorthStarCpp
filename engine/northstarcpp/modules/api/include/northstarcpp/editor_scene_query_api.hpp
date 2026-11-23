// Public versioned, read-only authoring scene inspection contract.
// No Qt, V8, renderer pointers, native payloads, or transient ECS handles.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace northstarcpp::editor {

struct EditorSceneSummary {
    std::string name;
    std::uint32_t version=0;
    std::size_t object_count=0;
    std::size_t component_count=0;
    std::size_t layer_count=0;
    std::size_t cell_count=0;
    std::size_t volume_count=0;
    std::size_t portal_count=0;
    std::uint64_t selected_id=0;  // 0 means none; scene-level component ID also 0
    bool dirty=false;
};
struct EditorSceneObjectDetails {
    std::uint64_t id=0;
    std::uint64_t parent_id=0;
    std::string name;
    std::string layer,cell,room,asset,script;
    std::array<float,3> position{},rotation{},scale{};
    float size=0.f;
    float mass=0.f;
    std::uint32_t color=0;
    bool visible=true,collision=true;
};
struct EditorSceneComponentDetails {
    std::uint64_t entity_id=0;
    std::string type;
    std::uint32_t version=0;
    std::size_t payload_bytes=0;
};

// Resource-safe, detached results; the owning Qt host is responsible for
// marshaling to its authoring thread and checking object existence.
// Unknown third-party blobs are reported by type/version/size ONLY.
class IEditorSceneQueryApi {
public:
    virtual ~IEditorSceneQueryApi()=default;
    virtual EditorSceneSummary summary() const=0;
    virtual std::optional<EditorSceneObjectDetails> getObject(
        std::uint64_t stable_id) const=0;
    // 0 requests scene-level components. Unknown nonzero IDs are rejected.
    virtual std::vector<EditorSceneComponentDetails> listComponents(
        std::uint64_t stable_id) const=0;
};
} // namespace northstarcpp::editor
