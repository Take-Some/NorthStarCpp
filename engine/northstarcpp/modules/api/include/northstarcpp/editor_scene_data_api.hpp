// Versioned, value-only scene inspection for JavaScript editor extensions and mods.
// Exposes reflected scalars; never exposes opaque ECS bytes or C++ pointers.
#pragma once
#include <northstarcpp/editor_scene_api.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace northstarcpp::editor {

struct EditorSceneObjectPage {
    std::uint64_t revision=0;
    std::uint64_t total=0;
    std::uint32_t page_index=0;
    std::vector<EditorSceneObject> objects; // at most 128
};
struct EditorReflectedScalar {
    std::string field;
    // Public, explicit wire kind; no platform-specific C++ type names.
    std::string kind;  // "uint32" or "float32"
    std::variant<std::uint32_t,float> value{std::uint32_t{0}};
};
struct EditorComponentFields {
    std::uint64_t entity_id=0;
    std::string type;
    std::uint32_t version=0;
    std::vector<EditorReflectedScalar> fields;
};

// Separate interface keeps existing IEditorSceneApi/IEditorSceneQueryApi ABI
// stable. All callbacks must run on the authoring owner thread.
class IEditorSceneDataApi {
public:
    virtual ~IEditorSceneDataApi()=default;
    // Client must use engine.editor.commands.getRevision() and retry on conflict.
    // Page indexes are zero-based. Beyond-end pages return empty objects.
    virtual EditorSceneObjectPage listObjectsPage(
        std::uint32_t page_index,std::uint64_t expected_revision) const=0;
    // Missing/opaque component -> null; invalid entity or stale revision -> error.
    // The scene-level component owner is ID 0.
    virtual std::optional<EditorComponentFields> getComponentFields(
        std::uint64_t id,std::string const& type,
        std::uint64_t expected_revision) const=0;
};
} // namespace northstarcpp::editor
