#pragma once
#include <northstarcpp/editor_scene_api.hpp>
#include <northstarcpp/editor_scene_query_api.hpp>
#include <northstarcpp/editor_scene_data_api.hpp>
#include <northstarcpp/editor_commands_api.hpp>
#include <northstarcpp/editor_materials_api.hpp>
#include <northstarcpp/editor_asset_transactions_api.hpp>
#include <northstarcpp/editor_runtime_data_api.hpp>
#include <northstarcpp/editor_vehicles_api.hpp>
#include <optional>
#include <atomic>
#include <functional>
#include <memory>
class QObject;
namespace northstarcpp::editor {
class EditorAssetTransactions;
std::shared_ptr<IEditorAssetTransactionsApi> make_qt_editor_asset_transactions_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::shared_ptr<EditorAssetTransactions>()> current_service,
    std::function<void(std::string const&)> on_commit={});
// GUI-thread dispatcher for the same public scene service used by native
// Editor panels and explicitly permissioned V8 scripts.
std::shared_ptr<IEditorSceneApi> make_qt_editor_scene_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::vector<EditorSceneObject>()> list,
    std::function<EditorSceneReceipt(std::uint64_t,std::string const&)> rename);

std::shared_ptr<IEditorMaterialsApi> make_qt_editor_materials_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::string(std::uint64_t)> get_assigned);

std::shared_ptr<IEditorVehiclesApi> make_qt_editor_vehicles_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<EditorVehicleAuthoringState(std::uint64_t)> describe,
    std::function<EditorCommandReceipt(std::uint64_t,float,bool,std::uint64_t)> set);

std::shared_ptr<IEditorRuntimeDataApi> make_qt_editor_runtime_data_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::vector<ProviderResolution>()> providers);

std::shared_ptr<IEditorCommandsApi> make_qt_editor_commands_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::uint64_t()> revision,
    std::function<EditorCommandReceipt(EditorCommandBatch const&)> execute);

std::shared_ptr<IEditorSceneDataApi> make_qt_editor_scene_data_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<EditorSceneObjectPage(std::uint32_t,std::uint64_t)> page,
    std::function<std::optional<EditorComponentFields>(
        std::uint64_t,std::string const&,std::uint64_t)> fields);

std::shared_ptr<IEditorSceneQueryApi> make_qt_editor_scene_query_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<EditorSceneSummary()> summary,
    std::function<std::optional<EditorSceneObjectDetails>(std::uint64_t)> get,
    std::function<std::vector<EditorSceneComponentDetails>(std::uint64_t)> components);
}
