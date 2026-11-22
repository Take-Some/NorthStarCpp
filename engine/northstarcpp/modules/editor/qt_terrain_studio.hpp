// Terrain Studio: Qt Manage/Sculpt/Paint authoring over engine.world.
#pragma once
#include <northstarcpp/landscape_entity.hpp>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
class QWidget;
namespace northstarcpp::editor {
class QtEditorViewport;
struct LandscapeCreateRequest {
    world::LandscapeDefinition definition{};
    std::string name="Landscape";
    Vector3 position{};
    float yaw_degrees=0.f;
};
using LandscapeCreateCallback=std::function<bool(LandscapeCreateRequest const&)>;
void openTerrainStudio(QWidget* parent,std::filesystem::path sceneFile,
                       std::string initialFollowEntity={},
                       double focusX=0.,double focusZ=0.,
                       QtEditorViewport* viewport=nullptr,
                       LandscapeCreateCallback onCreate={},
                       std::optional<LandscapeCreateRequest> selectedLandscape={});
}
