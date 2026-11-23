// GENERATED: tools/dev/generate_engine_api_script_contracts.py
// Do not edit; update schemas/engine_api_script_contracts.json.
#pragma once
#include <array>
namespace northstarcpp::api {
struct ScriptMethodContract {
    char const* capability;
    char const* method;
    bool editor_only;
    char const* permission;
    char const* returns;
    char const* params_json;
};
inline constexpr std::array<ScriptMethodContract,19> script_method_contracts{{
    {"engine.registry","listServices",false,"runtime","EngineServiceDescriptor[]","[]"},
    {"engine.registry","listMethods",false,"runtime","EngineScriptMethodDescriptor[]","[]"},
    {"engine.editor.assets.project","listPage",true,"editor.read","EditorAssetMetadata[]","[{\"name\":\"pageIndex\",\"type\":\"number\"}]"},
    {"engine.editor.assets.project","count",true,"editor.read","number","[]"},
    {"engine.editor.assets.shared","listPage",true,"editor.read","EditorAssetMetadata[]","[{\"name\":\"pageIndex\",\"type\":\"number\"}]"},
    {"engine.editor.assets.shared","count",true,"editor.read","number","[]"},
    {"engine.editor.reflection.components","listSchemas",true,"editor.read","SceneComponentSchema[]","[]"},
    {"engine.editor.scene","listObjects",true,"editor.read","EditorSceneObject[]","[]"},
    {"engine.editor.vehicles","describe",true,"editor.read","EditorVehicleAuthoringState","[{\"name\":\"id\",\"type\":\"string\"}]"},
    {"engine.editor.materials","getAssigned",true,"editor.read","string","[{\"name\":\"id\",\"type\":\"string\"}]"},
    {"engine.editor.runtime","listProviders",true,"editor.read","EngineRuntimeProvider[]","[]"},
    {"engine.editor.commands","getRevision",true,"editor.read","string","[]"},
    {"engine.editor.commands","execute",true,"editor.entity.write","EditorCommandBatchReceipt","[{\"name\":\"commands\",\"type\":\"EditorCommandOperation[]\"},{\"name\":\"expectedRevision\",\"type\":\"string\"}]"},
    {"engine.editor.scene","getSummary",true,"editor.read","EditorSceneSummary","[]"},
    {"engine.editor.scene","getObject",true,"editor.read","EditorSceneObjectDetails","[{\"name\":\"id\",\"type\":\"string\"}]"},
    {"engine.editor.scene","listComponents",true,"editor.read","EditorSceneComponentDetails[]","[{\"name\":\"id\",\"type\":\"string\"}]"},
    {"engine.editor.scene","listObjectsPage",true,"editor.read","EditorSceneObjectPage","[{\"name\":\"pageIndex\",\"type\":\"number\"},{\"name\":\"expectedRevision\",\"type\":\"string\"}]"},
    {"engine.editor.scene","getComponentFields",true,"editor.read","EditorComponentFields","[{\"name\":\"id\",\"type\":\"string\"},{\"name\":\"type\",\"type\":\"string\"},{\"name\":\"expectedRevision\",\"type\":\"string\"}]"},
    {"engine.editor.scene","renameObject",true,"editor.entity.write","EditorCommandReceipt","[{\"name\":\"id\",\"type\":\"string\"},{\"name\":\"name\",\"type\":\"string\"}]"},
}};
} // namespace northstarcpp::api
