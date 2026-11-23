// Editor vehicle authoring facade. V1 exposes the vehicle's authored
// scene physics metadata; live rig/seat telemetry is a separate runtime API.
#pragma once
#include <northstarcpp/editor_commands_api.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace northstarcpp::editor {
struct EditorVehicleAuthoringState {
    std::uint64_t entity_id=0;
    std::string name;
    std::string asset_reference;
    float mass_kg=0.f;
    bool collision=true;
    // Only metadata: component binary payloads are never exposed.
    std::vector<std::string> component_types;
};
class IEditorVehiclesApi {
public:
    virtual ~IEditorVehiclesApi()=default;
    // Returns an authored Scene object's vehicle-relevant physics values,
    // not a guarantee that a native vehicle rig is configured or active.
    virtual EditorVehicleAuthoringState describe(std::uint64_t id) const=0;
    virtual EditorCommandReceipt setPhysics(std::uint64_t id,float mass_kg,
        bool collision,std::uint64_t expected_revision) const=0;
};
} // namespace northstarcpp::editor
