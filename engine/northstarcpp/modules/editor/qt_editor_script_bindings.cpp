// Engine editor Script API callbacks and extension manifest parsing.
// Intentionally independent from Script Console and its widget tree.
#include "qt_editor_script_bindings.hpp"
#include <northstarcpp/editor_scene_api.hpp>
#include <northstarcpp/editor_scene_query_api.hpp>
#include <northstarcpp/editor_scene_data_api.hpp>
#include <northstarcpp/editor_commands_api.hpp>
#include <northstarcpp/engine_api_script_bridge.hpp>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonParseError>
#include <QByteArray>
#include <QString>
#include <QDir>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace northstarcpp::editor {
namespace {
std::uint64_t read_scene_id(std::string_view args) {
    if(args.size()>128)throw std::invalid_argument("Scene API query too large");
    QJsonParseError parse{};
    auto const doc=QJsonDocument::fromJson(
        QByteArray(args.data(),qsizetype(args.size())),&parse);
    if(parse.error!=QJsonParseError::NoError ||
       !doc.isArray() || doc.array().size()!=1 ||
       !doc.array().at(0).isString())
        throw std::invalid_argument("Expected one decimal scene entity ID string");
    auto const idText=doc.array().at(0).toString();
    if(idText.isEmpty() || idText.size()>20)
        throw std::invalid_argument("Invalid scene entity ID length");
    for(auto const digit:idText)
        if(digit.unicode()<'0' || digit.unicode()>'9')
            throw std::invalid_argument("Scene entity ID must contain decimal digits");
    bool ok=false;
    auto const id=idText.toULongLong(&ok,10);
    if(!ok)throw std::out_of_range("Scene entity ID outside uint64 range");
    return id;
}
std::string scene_json(QJsonDocument const& doc) {
    auto const data=doc.toJson(QJsonDocument::Compact);
    if(data.size()>1048576)
        throw std::length_error("Scene API response exceeds 1 MiB");
    return data.toStdString();
}
std::shared_ptr<const IEditorSceneQueryApi> resolve_scene_queries(
    std::weak_ptr<api::EngineApiRegistry> const& weak) {
    auto host=weak.lock();
    if(!host)throw std::runtime_error("Editor host unavailable");
    auto query=host->resolve<IEditorSceneQueryApi>(
        "engine.editor.scene.query",api::ApiContext::editor);
    if(!query)throw std::runtime_error("Scene inspection API unavailable");
    return query;
}
QJsonArray vec3(std::array<float,3> const& values) {
    return QJsonArray{double(values[0]),double(values[1]),double(values[2])};
}
std::uint64_t strict_command_id(QString const& text) {
    if(text.isEmpty() || text.size()>20)
        throw std::invalid_argument("Expected decimal uint64 ID string");
    for(QChar c:text)
        if(c.unicode()<'0' || c.unicode()>'9')
            throw std::invalid_argument("ID must use ASCII decimal digits");
    bool ok=false;
    auto const id=text.toULongLong(&ok,10);
    if(!ok)throw std::out_of_range("ID outside uint64 range");
    return id;
}
}
void bind_scene_methods(
    ScriptRuntime& runtime,std::shared_ptr<api::EngineApiRegistry> registry,
    bool read,bool write,std::uint64_t allowedId) {
    std::weak_ptr<api::EngineApiRegistry> weak=registry;
    if(read)runtime.bind("engine.editor.scene","listObjects",
        [weak](std::string_view args)->std::string {
            if(args!="[]")throw std::invalid_argument("listObjects expects zero arguments");
            auto host=weak.lock();
            if(!host)throw std::runtime_error("Editor host unavailable");
            auto scene=host->resolve<IEditorSceneApi>(
                "engine.editor.scene",api::ApiContext::editor);
            if(!scene)throw std::runtime_error("Editor Scene API unavailable");
            auto objects=scene->listObjects();
            if(objects.size()>4096)
                throw std::length_error("Scene API list exceeds 4096 records; pagination required");
            QJsonArray array;
            for(auto const& object:objects) {
                QJsonObject item;
                item.insert("id",QString::number(object.id));
                item.insert("name",QString::fromStdString(object.name));
                item.insert("visible",object.visible);
                array.append(item);
            }
            auto const bytes=QJsonDocument(array).toJson(QJsonDocument::Compact);
            if(bytes.size()>1048576)
                throw std::length_error("Scene API response exceeds 1 MiB");
            return bytes.toStdString();
        });
    if(read) {
        runtime.bind("engine.editor.scene","getSummary",
            [weak](std::string_view args)->std::string {
                if(args!="[]")throw std::invalid_argument("getSummary expects no arguments");
                auto const value=resolve_scene_queries(weak)->summary();
                QJsonObject summary;
                summary.insert("name",QString::fromStdString(value.name));
                summary.insert("version",int(value.version));
                summary.insert("objectCount",double(value.object_count));
                summary.insert("componentCount",double(value.component_count));
                summary.insert("layerCount",double(value.layer_count));
                summary.insert("cellCount",double(value.cell_count));
                summary.insert("volumeCount",double(value.volume_count));
                summary.insert("portalCount",double(value.portal_count));
                summary.insert("selectedId",value.selected_id?
                    QJsonValue(QString::number(value.selected_id)):QJsonValue::Null);
                summary.insert("dirty",value.dirty);
                return scene_json(QJsonDocument(summary));
            });
        runtime.bind("engine.editor.scene","getObject",
            [weak](std::string_view args)->std::string {
                auto const id=read_scene_id(args);
                auto const found=resolve_scene_queries(weak)->getObject(id);
                if(!found)return "null";
                QJsonObject object;
                object.insert("id",QString::number(found->id));
                object.insert("parentId",QString::number(found->parent_id));
                object.insert("name",QString::fromStdString(found->name));
                object.insert("layer",QString::fromStdString(found->layer));
                object.insert("cell",QString::fromStdString(found->cell));
                object.insert("room",QString::fromStdString(found->room));
                object.insert("asset",QString::fromStdString(found->asset));
                object.insert("script",QString::fromStdString(found->script));
                object.insert("position",vec3(found->position));
                object.insert("rotation",vec3(found->rotation));
                object.insert("scale",vec3(found->scale));
                object.insert("size",double(found->size));
                object.insert("mass",double(found->mass));
                object.insert("color",double(found->color));
                object.insert("visible",found->visible);
                object.insert("collision",found->collision);
                return scene_json(QJsonDocument(object));
            });
        runtime.bind("engine.editor.scene","listComponents",
            [weak](std::string_view args)->std::string {
                auto const id=read_scene_id(args);
                auto const values=resolve_scene_queries(weak)->listComponents(id);
                if(values.size()>4096)
                    throw std::length_error("Too many components for one entity");
                QJsonArray records;
                for(auto const& value:values) {
                    QJsonObject component;
                    component.insert("entityId",QString::number(value.entity_id));
                    component.insert("type",QString::fromStdString(value.type));
                    component.insert("version",int(value.version));
                    component.insert("payloadBytes",double(value.payload_bytes));
                    records.append(component);
                }
                return scene_json(QJsonDocument(records));
            });
    }
    if(read) {
        runtime.bind("engine.editor.scene","listObjectsPage",
            [weak](std::string_view args)->std::string {
                if(args.size()>128)throw std::invalid_argument(
                    "Scene page query too large");
                QJsonParseError parse{};
                auto doc=QJsonDocument::fromJson(
                    QByteArray(args.data(),qsizetype(args.size())),&parse);
                if(parse.error!=QJsonParseError::NoError ||
                   !doc.isArray() || doc.array().size()!=2 ||
                   !doc.array()[0].isDouble() || !doc.array()[1].isString())
                    throw std::invalid_argument(
                        "listObjectsPage expects (pageIndex:number,revision:string)");
                auto const number=doc.array()[0].toDouble();
                if(!std::isfinite(number) || number<0 ||
                   number>double(UINT32_MAX) || std::floor(number)!=number)
                    throw std::invalid_argument("Invalid scene page index");
                auto const revision=strict_command_id(doc.array()[1].toString());
                auto host=weak.lock();
                if(!host)throw std::runtime_error("Editor host unavailable");
                auto const result=host->resolve<IEditorSceneDataApi>(
                    "engine.editor.scene.data",api::ApiContext::editor);
                if(!result)throw std::runtime_error("Editor Scene Data API unavailable");
                auto page=result->listObjectsPage(std::uint32_t(number),revision);
                QJsonObject response;
                response.insert("revision",QString::number(page.revision));
                response.insert("total",double(page.total));
                response.insert("pageIndex",double(page.page_index));
                QJsonArray records;
                if(page.objects.size()>128)
                    throw std::length_error("Scene data provider exceeded page size");
                for(auto const& object:page.objects) {
                    QJsonObject item;
                    item.insert("id",QString::number(object.id));
                    item.insert("name",QString::fromStdString(object.name));
                    item.insert("visible",object.visible);
                    records.append(item);
                }
                response.insert("objects",records);
                return scene_json(QJsonDocument(response));
            });
        runtime.bind("engine.editor.scene","getComponentFields",
            [weak](std::string_view args)->std::string {
                if(args.size()>512)throw std::invalid_argument(
                    "Component field query too large");
                QJsonParseError parse{};
                auto doc=QJsonDocument::fromJson(
                    QByteArray(args.data(),qsizetype(args.size())),&parse);
                if(parse.error!=QJsonParseError::NoError ||
                   !doc.isArray() || doc.array().size()!=3 ||
                   !doc.array()[0].isString() || !doc.array()[1].isString() ||
                   !doc.array()[2].isString())
                    throw std::invalid_argument(
                        "getComponentFields expects (id,type,revision strings)");
                auto const id=strict_command_id(doc.array()[0].toString());
                auto const type=doc.array()[1].toString().toUtf8().toStdString();
                auto const revision=strict_command_id(doc.array()[2].toString());
                auto host=weak.lock();
                if(!host)throw std::runtime_error("Editor host unavailable");
                auto service=host->resolve<IEditorSceneDataApi>(
                    "engine.editor.scene.data",api::ApiContext::editor);
                if(!service)throw std::runtime_error("Editor Scene Data API unavailable");
                auto component=service->getComponentFields(id,type,revision);
                if(!component)return "null";
                QJsonObject response;
                response.insert("entityId",QString::number(component->entity_id));
                response.insert("type",QString::fromStdString(component->type));
                response.insert("version",double(component->version));
                if(component->fields.size()>128)
                    throw std::length_error("Too many reflected component fields");
                QJsonArray fields;
                for(auto const& field:component->fields) {
                    QJsonObject item;
                    item.insert("name",QString::fromStdString(field.field));
                    item.insert("kind",QString::fromStdString(field.kind));
                    if(auto value=std::get_if<std::uint32_t>(&field.value))
                        item.insert("value",double(*value));
                    else {
                        auto const f=std::get<float>(field.value);
                        if(!std::isfinite(f))
                            throw std::runtime_error("Non-finite reflected field value");
                        item.insert("value",double(f));
                    }
                    fields.append(item);
                }
                response.insert("fields",fields);
                return scene_json(QJsonDocument(response));
            });
    }
    if(read && write && allowedId)
        runtime.bind("engine.editor.scene","renameObject",
            [weak,allowedId](std::string_view args)->std::string {
                if(args.size()>2048)
                    throw std::invalid_argument("Scene command arguments too large");
                QJsonParseError parse{};
                auto const values=QJsonDocument::fromJson(
                    QByteArray(args.data(),qsizetype(args.size())),&parse);
                if(parse.error!=QJsonParseError::NoError ||
                   !values.isArray() || values.array().size()!=2)
                    throw std::invalid_argument("renameObject expects [id:string,name:string]");
                auto const array=values.array();
                if(!array.at(0).isString() || !array.at(1).isString())
                    throw std::invalid_argument("Scene command requires string arguments");
                auto const idText=array.at(0).toString();
                if(idText.isEmpty() || idText.size()>20)
                    throw std::invalid_argument("Invalid stable object ID");
                for(auto const digit:idText)
                    if(digit.unicode()<'0' || digit.unicode()>'9')
                        throw std::invalid_argument("Stable object ID must be decimal");
                bool ok=false;
                auto const id=idText.toULongLong(&ok,10);
                if(!ok || !id || id!=allowedId)
                    throw std::runtime_error("Scene object write not authorized");
                auto host=weak.lock();
                if(!host)throw std::runtime_error("Editor host unavailable");
                auto scene=host->resolve<IEditorSceneApi>(
                    "engine.editor.scene",api::ApiContext::editor);
                if(!scene)throw std::runtime_error("Editor Scene API unavailable");
                auto const receipt=scene->renameObject(
                    id,array.at(1).toString().toUtf8().toStdString());
                QJsonObject result;
                result.insert("changed",receipt.changed);
                result.insert("entityId",QString::number(receipt.entity_id));
                result.insert("transactionId",double(receipt.transaction_id));
                result.insert("operation",QString::fromStdString(receipt.operation));
                return QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString();
            });
}
void bind_command_methods(
    ScriptRuntime& runtime,std::shared_ptr<api::EngineApiRegistry> registry,
    bool canRead,bool canWrite,std::uint64_t allowedId,
    bool componentWrite,std::string allowedType,std::string allowedField) {
    std::weak_ptr<api::EngineApiRegistry> weak=registry;
    if(canRead)runtime.bind("engine.editor.commands","getRevision",
        [weak](std::string_view args)->std::string {
            if(args!="[]")
                throw std::invalid_argument("getRevision expects no arguments");
            auto host=weak.lock();
            if(!host)throw std::runtime_error("Editor host unavailable");
            auto svc=host->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!svc)throw std::runtime_error("Editor Commands unavailable");
            return std::string("\"")+std::to_string(svc->revision())+"\"";
        });
    if(!canRead || !canWrite || !allowedId)return;
    runtime.bind("engine.editor.commands","execute",
        [weak,allowedId,componentWrite,
         allowedType=std::move(allowedType),
         allowedField=std::move(allowedField)](
            std::string_view args)->std::string {
            if(args.size()>65536)
                throw std::invalid_argument("Editor command request too large");
            QJsonParseError error{};
            auto const doc=QJsonDocument::fromJson(
                QByteArray(args.data(),qsizetype(args.size())),&error);
            if(error.error!=QJsonParseError::NoError ||
               !doc.isArray() || doc.array().size()!=2 ||
               !doc.array()[0].isArray() || !doc.array()[1].isString())
                throw std::invalid_argument(
                    "execute expects (operations[], expectedRevision:string)");
            auto const commands=doc.array()[0].toArray();
            if(commands.empty() || commands.size()>128)
                throw std::invalid_argument("Expected 1-128 commands");
            auto const expected=strict_command_id(doc.array()[1].toString());
            if(!expected)
                throw std::invalid_argument("Script command requires nonzero revision");
            EditorCommandBatch batch;
            batch.expected_revision=expected;
            batch.operations.reserve(std::size_t(commands.size()));
            for(auto const& value:commands) {
                if(!value.isObject())
                    throw std::invalid_argument("Command must be an object");
                auto const object=value.toObject();
                if(!object.value("id").isString() ||
                   !object.value("type").isString())
                    throw std::invalid_argument("Command requires string id and type");
                auto const id=strict_command_id(object.value("id").toString());
                if(id!=allowedId)
                    throw std::runtime_error("Editor command target not authorized");
                EditorCommand command;
                command.entity_id=id;
                auto const kind=object.value("type").toString();
                if(kind=="rename") {
                    if(!object.value("name").isString())
                        throw std::invalid_argument("Rename needs a string name");
                    command.kind=EditorCommandKind::rename;
                    command.text=object.value("name").toString().toUtf8().toStdString();
                }else if(kind=="position" || kind=="rotation" || kind=="scale") {
                    auto const vector=object.value("value");
                    if(!vector.isArray() || vector.toArray().size()!=3)
                        throw std::invalid_argument("Transform requires 3 numbers");
                    for(int i=0;i<3;++i) {
                        auto const entry=vector.toArray()[i];
                        if(!entry.isDouble() || !std::isfinite(entry.toDouble()) ||
                           std::abs(entry.toDouble())>1.e7)
                            throw std::invalid_argument("Invalid transform value");
                        command.value[std::size_t(i)]=float(entry.toDouble());
                    }
                    command.kind=kind=="position"?EditorCommandKind::set_position:
                                 kind=="rotation"?EditorCommandKind::set_rotation:
                                                  EditorCommandKind::set_scale;
                }else if(kind=="visibility") {
                    if(!object.value("visible").isBool())
                        throw std::invalid_argument("Visibility requires boolean visible");
                    command.kind=EditorCommandKind::set_visibility;
                    command.flag=object.value("visible").toBool();
                }else if(kind=="parent") {
                    // Only the grant-scoped actor is mutated. Ancestor
                    // existence and cycle checks are native responsibilities.
                    if(!object.value("parentId").isString())
                        throw std::invalid_argument("Parent requires decimal parentId");
                    command.kind=EditorCommandKind::set_parent;
                    command.related_entity_id=
                        strict_command_id(object.value("parentId").toString());
                }else if(kind=="layer") {
                    if(!object.value("layer").isString())
                        throw std::invalid_argument("Layer requires string layer");
                    auto text=object.value("layer").toString();
                    if(text.isEmpty() || text.toUtf8().size()>128)
                        throw std::invalid_argument("Layer name outside limits");
                    command.kind=EditorCommandKind::set_layer;
                    command.text=text.toUtf8().toStdString();
                }else if(kind=="componentField") {
                    // Allowed actor AND exact schema type AND exact field.
                    if(!componentWrite ||
                       object.value("componentType").toString().toStdString()!=allowedType ||
                       object.value("field").toString().toStdString()!=allowedField)
                        throw std::runtime_error("Component field write not authorized");
                    auto const version=object.value("componentVersion");
                    if(!version.isDouble() || !std::isfinite(version.toDouble()) ||
                       version.toDouble()<1 || version.toDouble()>double(UINT32_MAX) ||
                       std::floor(version.toDouble())!=version.toDouble())
                        throw std::invalid_argument("Invalid component schema version");
                    command.kind=EditorCommandKind::set_component_field;
                    command.component_type=allowedType;
                    command.component_version=std::uint32_t(version.toDouble());
                    command.field_label=allowedField;
                    auto const scalar=object.value("value");
                    if(!scalar.isDouble() || !std::isfinite(scalar.toDouble()))
                        throw std::invalid_argument("Component field must be numeric");
                    auto const n=scalar.toDouble();
                    auto const format=object.value("valueKind").toString();
                    if(format=="uint32") {
                        if(n<0 || n>double(UINT32_MAX) || std::floor(n)!=n)
                            throw std::invalid_argument("UInt32 field out of range");
                        command.field_value=std::uint32_t(n);
                    }else if(format=="float32") {
                        if(std::abs(n)>1.e7 || !std::isfinite(float(n)))
                            throw std::invalid_argument("Float32 field out of range");
                        command.field_value=float(n);
                    }else throw std::invalid_argument(
                        "Expected valueKind uint32 or float32");
                }else {
                    throw std::invalid_argument("Script command kind not permitted");
                }
                batch.operations.push_back(std::move(command));
            }
            auto host=weak.lock();
            if(!host)throw std::runtime_error("Editor host unavailable");
            auto svc=host->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!svc)throw std::runtime_error("Editor Commands unavailable");
            auto const receipt=svc->execute(batch);
            QJsonObject result;
            result.insert("changed",receipt.changed);
            result.insert("revision",QString::number(receipt.revision));
            result.insert("operationsApplied",int(receipt.operations_applied));
            result.insert("operation",QString::fromStdString(receipt.operation));
            return scene_json(QJsonDocument(result));
        });
}
// Only a user-approved, project-scoped VFS index is executable.
// Manifest entries can request editor.read, never mutation or native access.
std::vector<script_extensions::Manifest> read_extension_index(
    AssetStore const& assets,bool allowRead,bool allowEntityWrite,
    bool allowComponentWrite,std::uint64_t allowedId,
    std::string const& allowedType,std::string const& allowedField,
    std::string const& approvedExtensionId) {
    constexpr char const* indexPath="scripts/extensions/index.json";
    auto const length=assets.size(indexPath);
    if(length>65536u)
        throw std::length_error("Extension index exceeds 64 KiB");
    auto const bytes=assets.read(indexPath);
    if(bytes.empty() || bytes.size()>65536u)
        throw std::invalid_argument("Missing or empty extension index");
    QJsonParseError parse{};
    auto const document=QJsonDocument::fromJson(
        QByteArray(reinterpret_cast<char const*>(bytes.data()),
                   int(bytes.size())),&parse);
    if(parse.error!=QJsonParseError::NoError || !document.isObject())
        throw std::invalid_argument("Malformed extension index JSON");
    auto const root=document.object();
    if(root.value("schema").toString()!="northstar.editor.extensions.v1" ||
       !root.value("extensions").isArray())
        throw std::invalid_argument("Unsupported extension manifest schema");
    auto const entries=root.value("extensions").toArray();
    if(entries.size()>16)
        throw std::length_error("Maximum 16 extensions per project");
    std::vector<script_extensions::Manifest> mods;
    std::unordered_set<std::string> identities;
    mods.reserve(std::size_t(entries.size()));
    for(auto const& item:entries) {
        if(!item.isObject())
            throw std::invalid_argument("Extension entry must be an object");
        auto const obj=item.toObject();
        if(!obj.value("id").isString() ||
           !obj.value("version").isString() ||
           !obj.value("entry").isString() ||
           !obj.value("permissions").isArray())
            throw std::invalid_argument("Incomplete extension metadata");
        script_extensions::Manifest spec;
        spec.id=obj.value("id").toString().toUtf8().toStdString();
        spec.version=obj.value("version").toString().toUtf8().toStdString();
        spec.entry=obj.value("entry").toString().toUtf8().toStdString();
        if(obj.contains("enabled") && !obj.value("enabled").isBool())
            throw std::invalid_argument("Extension enabled must be boolean");
        spec.enabled=obj.value("enabled").toBool(true);
        if(obj.contains("dependencies")) {
            if(!obj.value("dependencies").isArray())
                throw std::invalid_argument("Extension dependencies must be an array");
            auto deps=obj.value("dependencies").toArray();
            if(deps.size()>16)
                throw std::length_error("Extension dependency list too large");
            for(auto const& raw:deps) {
                if(!raw.isString())
                    throw std::invalid_argument("Extension dependency must be an ID");
                spec.dependencies.push_back(raw.toString().toUtf8().toStdString());
            }
        }
        script_extensions::Host::check_manifest(spec);
        if(!identities.insert(spec.id).second)
            throw std::invalid_argument("Duplicate extension ID");
        for(auto const& permission:obj.value("permissions").toArray()) {
            if(!permission.isString())
                throw std::invalid_argument("Permission must be a string");
            auto const request=permission.toString();
            // A disabled extension requests no effective grants. Allow it to
            // remain in the project index without forcing approval, while
            // still validating every declared capability name.
            if(!spec.enabled) {
                if(request!="editor.read" &&
                   request!="editor.entity.write" &&
                   request!="editor.component.write")
                    throw std::runtime_error("Unsupported extension capability");
                continue;
            }
            if(request=="editor.read") {
                if(!allowRead)throw std::runtime_error(
                    "Editor metadata permission not explicitly approved");
                spec.editor_metadata_read=true;
            }else if(request=="editor.entity.write") {
                if(!allowRead || !allowEntityWrite || !allowedId ||
                   spec.id!=approvedExtensionId)
                    throw std::runtime_error(
                        "Extension authoring permission not approved for this mod ID");
                spec.editor_entity_write=true;
                spec.editor_metadata_read=true;
                spec.allowed_entity_id=allowedId;
            }else if(request=="editor.component.write") {
                if(!allowComponentWrite || !allowEntityWrite || !allowedId ||
                   spec.id!=approvedExtensionId ||
                   allowedType.empty() || allowedField.empty())
                    throw std::runtime_error(
                        "Extension component field grant not explicitly approved");
                spec.editor_component_write=true;
                spec.editor_entity_write=true;
                spec.editor_metadata_read=true;
                spec.allowed_entity_id=allowedId;
                spec.allowed_component_type=allowedType;
                spec.allowed_component_field=allowedField;
            }else throw std::runtime_error("Unsupported extension capability");
        }
        script_extensions::Host::check_manifest(spec);
        mods.push_back(std::move(spec));
    }
    return mods;
}
} // namespace northstarcpp::editor
