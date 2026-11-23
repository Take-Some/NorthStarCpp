// Public typed Editor authoring transactions. Values only; no Qt/Scene pointers.
#pragma once
#include <array>
#include <memory>
#include <cstdint>
#include <string>
#include <vector>
#include <variant>
#include <northstarcpp/scene.hpp>

namespace northstarcpp::editor {

enum class EditorCommandKind : std::uint8_t {
    rename, set_position, set_rotation, set_scale, assign_material,
    set_component_field, create_component, remove_component,
    replace_component,
    set_mass, set_size, set_asset, set_collision, set_visibility,
    set_parent, set_layer, create_actor, duplicate_actor, delete_actor,
    instantiate_prefab, create_character, create_player_blueprint,
    bind_visual_prefab, apply_collider_document, apply_player_blueprint_document
};
struct EditorCommand {
    EditorCommandKind kind=EditorCommandKind::rename;
    std::uint64_t entity_id=0; // stable SceneNode::id, never runtime ECS handle
    std::string text;          // name or virtual material reference
    std::array<float,3> value{}; // position/rotation/scale, mass uses x
    bool flag=false; // collision / visibility flag
    std::uint64_t related_entity_id=0; // set_parent: 0 detaches to scene root
    // Native-only structural authoring. Script adapters must never deserialize
    // arbitrary SceneObject or expose unscoped create/delete/duplicate.
    SceneObject actor_blob{};
    // Native-only immutable V3 template; copied into a scene transaction.
    std::shared_ptr<Scene const> prefab_document;
    // Trusted native prepared Scene V3 document for compound authoring only.
    // The executor validates unaffected records before the commit.
    // Never accepted by the V8 adapter.
    std::shared_ptr<Scene const> authored_document;
    // Only registered, versioned, explicitly authorable scalar fields.
    // Unknown binary payloads never become generic script write targets.
    std::string component_type;
    std::uint32_t component_version=0;
    std::string field_label;
    std::variant<std::uint32_t,float> field_value{std::uint32_t{0}};
    // Native-only authoring payload. Never exposed by the V8 command adapter.
    SceneComponentBlob component_blob{};
};
struct EditorCommandBatch {
    std::vector<EditorCommand> operations;
    // 0 means "latest" only for trusted native panels; V8 must send an
    // explicitly observed nonzero revision.
    std::uint64_t expected_revision=0;
};
struct EditorCommandReceipt {
    bool changed=false;
    std::uint64_t revision=0;
    std::uint32_t operations_applied=0;
    std::string operation="transaction";
    std::uint64_t created_entity_id=0; // native-only structural receipt
};
class IEditorCommandsApi {
public:
    virtual ~IEditorCommandsApi()=default;
    virtual std::uint64_t revision() const=0;
    // Validate and commit all changes atomically, or commit none.
    // One history checkpoint for a changed batch; none for a no-op.
    virtual EditorCommandReceipt execute(EditorCommandBatch const&) const=0;
};
} // namespace northstarcpp::editor
