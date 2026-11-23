// Shared C++ component reflection contract. Reuses NorthStar's existing
// scene-component plugin schemas; does not invent a parallel type database.
#pragma once
#include <northstarcpp/scene_component_registry.hpp>
#include <optional>
#include <string>
#include <vector>

namespace northstarcpp::editor {

class IComponentReflection {
public:
    virtual ~IComponentReflection() = default;
    virtual std::optional<SceneComponentSchemaInfo> schema(
        std::string const& type) const = 0;
    virtual std::vector<SceneComponentSchemaInfo> schemas() const = 0;
    virtual std::optional<SceneComponentFieldValue> read(
        SceneComponentBlob const& component,
        SceneComponentField const& field) const = 0;
};

class NativeComponentReflection final : public IComponentReflection {
public:
    std::optional<SceneComponentSchemaInfo> schema(
        std::string const& type) const override {
        return scene_component_schema(type);
    }
    std::vector<SceneComponentSchemaInfo> schemas() const override {
        return list_scene_component_schemas();
    }
    std::optional<SceneComponentFieldValue> read(
        SceneComponentBlob const& component,
        SceneComponentField const& field) const override {
        return read_scene_component_field(component,field);
    }
};

} // namespace northstarcpp::editor
