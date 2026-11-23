// Public Editor Scene API, independent of Qt, Flecs and V8.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace northstarcpp::editor {
struct EditorSceneObject {
    std::uint64_t id=0;
    std::string name;
    bool visible=true;
};
struct EditorSceneReceipt {
    bool changed=false;
    std::uint64_t entity_id=0;
    std::uint64_t transaction_id=0;
    std::string operation;
};
class IEditorSceneApi {
public:
    virtual ~IEditorSceneApi()=default;
    // Returns detached value data only; no native Scene* or provider handles.
    virtual std::vector<EditorSceneObject> listObjects() const=0;
    // Exactly one validated authoring transaction, one undo checkpoint when
    // changed, and no history entry for no-op or rejected operations.
    virtual EditorSceneReceipt renameObject(
        std::uint64_t stable_id,std::string const& name) const=0;
};
} // namespace northstarcpp::editor
