// Read-only, value-based Editor Material authoring queries.
#pragma once
#include <cstdint>
#include <string>
namespace northstarcpp::editor {
class IEditorMaterialsApi {
public:
    virtual ~IEditorMaterialsApi()=default;
    // Returns the current YMAT virtual reference (or empty if unassigned).
    // Throws for stale/unknown authored object IDs.
    virtual std::string getAssigned(std::uint64_t entity_id) const=0;
};
} // namespace northstarcpp::editor
