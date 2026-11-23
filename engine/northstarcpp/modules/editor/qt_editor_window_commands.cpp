// Shared transactional authoring for native Qt panels and trusted V8.
// One validated copy-on-write commit and one Undo checkpoint per batch.
#include "qt_editor_window.hpp"
#include "qt_editor_script_console.hpp"
#include "editor_tools.hpp"
#include "editor_prefab.hpp"
#include "editor_visual_prefab.hpp"
#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/player_character_components.hpp>
#include <northstarcpp/scene_component_registry.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <tuple>
#include <stdexcept>
#include <QByteArray>
#include <QString>
#include <QJsonObject>
#include <QJsonDocument>

namespace northstarcpp::editor {
namespace {
void validate_name(std::string const& bytes) {
    if(bytes.empty() || bytes.size()>512 || bytes.find('\0')!=std::string::npos)
        throw std::invalid_argument("Object name must contain 1-120 valid characters");
    auto const name=QString::fromUtf8(bytes.data(),qsizetype(bytes.size()));
    if(name.isEmpty() || name.size()>120 || name.trimmed()!=name ||
       name.toUtf8()!=QByteArray(bytes.data(),qsizetype(bytes.size())))
        throw std::invalid_argument("Invalid UTF-8 object name");
    for(QChar c:name)
        if(c.isNull() || c.category()==QChar::Other_Control)
            throw std::invalid_argument("Object name contains control characters");
}
void validate_vector(std::array<float,3> const& values) {
    for(float value:values)
        if(!std::isfinite(value) || std::abs(value)>1.e7f)
            throw std::invalid_argument("Scene transform out of range");
}
}
EditorCommandReceipt QtEditorWindow::applyCommandsViaApi(
    EditorCommandBatch const& batch) {
    if(batch.operations.empty() || batch.operations.size()>128)
        throw std::invalid_argument("Expected 1-128 Editor Commands");
    if(batch.expected_revision && batch.expected_revision!=scene_api_revision_)
        throw std::runtime_error("Scene revision conflict; refresh before editing");
    if(gizmoBefore_)
        throw std::runtime_error("Cannot author commands during active gizmo drag");
    auto next=scene_;
    bool changed=false;
    std::uint64_t created_entity_id=0;
    for(auto const& command:batch.operations) {
        auto const idOptional=command.kind==EditorCommandKind::create_actor ||
            command.kind==EditorCommandKind::instantiate_prefab ||
            command.kind==EditorCommandKind::create_character ||
            command.kind==EditorCommandKind::create_player_blueprint ||
            command.kind==EditorCommandKind::create_component ||
            command.kind==EditorCommandKind::remove_component;
        if(!command.entity_id && !idOptional)
            throw std::invalid_argument("Editor Command requires stable nonzero ID");
        auto const found=std::find_if(next.objects.begin(),next.objects.end(),
            [&](SceneObject const& o){return o.node.id==command.entity_id;});
        if(command.entity_id && found==next.objects.end() &&
           command.kind!=EditorCommandKind::create_actor)
            throw std::out_of_range("Editor Command target does not exist");
        auto const index=std::size_t(found-next.objects.begin());
        switch(command.kind) {
        case EditorCommandKind::set_parent: {
            if(next.version!=3)
                throw std::invalid_argument("Hierarchy editing requires Scene V3");
            auto const parent=command.related_entity_id;
            if(parent==command.entity_id)
                throw std::invalid_argument("Actor cannot parent itself");
            if(parent) {
                auto cursor=parent;
                bool reached_root=false;
                for(std::size_t depth=0;depth<=next.objects.size();++depth) {
                    if(cursor==command.entity_id)
                        throw std::invalid_argument("Hierarchy cycle rejected");
                    auto const ancestor=std::find_if(
                        next.objects.begin(),next.objects.end(),
                        [cursor](SceneObject const& o){return o.node.id==cursor;});
                    if(ancestor==next.objects.end())
                        throw std::out_of_range("Hierarchy parent does not exist");
                    cursor=ancestor->node.parent;
                    if(!cursor){reached_root=true;break;}
                }
                if(!reached_root)
                    throw std::invalid_argument("Hierarchy ancestry is cyclic");
            }
            if(found->node.parent!=parent) {
                found->node.parent=parent;
                changed=true;
            }
            break;
        }
        case EditorCommandKind::set_layer: {
            if(next.version!=3)
                throw std::invalid_argument("Layer editing requires Scene V3");
            bool const known=command.text=="Default" ||
                std::any_of(next.layers.begin(),next.layers.end(),
                    [&](SceneLayer const& layer){return layer.name==command.text;});
            if(!known)
                throw std::invalid_argument("Unknown scene layer");
            if(found->node.layer!=command.text) {
                found->node.layer=command.text;
                changed=true;
            }
            break;
        }
        case EditorCommandKind::create_actor: {
            if(next.version!=3)
                throw std::invalid_argument("Actor creation requires Scene V3");
            if(next.objects.size()>=max_scene_objects)
                throw std::length_error("Scene entity limit reached");
            auto actor=command.actor_blob;
            validate_name(actor.name);
            if(command.entity_id && actor.node.id!=command.entity_id)
                throw std::invalid_argument("Actor ID mismatch");
            if(!actor.node.id) {
                for(auto const& other:next.objects)
                    actor.node.id=std::max(actor.node.id,other.node.id);
                if(actor.node.id==std::numeric_limits<std::uint64_t>::max())
                    throw std::overflow_error("Actor ID range exhausted");
                ++actor.node.id;
            }
            if(std::any_of(next.objects.begin(),next.objects.end(),
                    [&](SceneObject const& o){return o.node.id==actor.node.id;}))
                throw std::invalid_argument("Duplicate actor ID");
            created_entity_id=actor.node.id;
            next.objects.push_back(std::move(actor));
            changed=true;
            break;
        }
        case EditorCommandKind::create_player_blueprint: {
            if(next.version!=3)
                throw std::invalid_argument("Player Blueprint requires Scene V3");
            player_blueprint::Mesh visual;
            visual.prefab=command.text;
            auto const created=player_blueprint::create(
                next,command.actor_blob.name,command.actor_blob.position,
                command.actor_blob.node.asset,command.flag,visual);
            created_entity_id=created.pawn;
            changed=true;
            break;
        }
        case EditorCommandKind::create_character: {
            if(next.version!=3)
                throw std::invalid_argument("Character creation requires Scene V3");
            if(next.objects.size()>=max_scene_objects)
                throw std::length_error("Scene actor limit reached");
            validate_name(command.actor_blob.name);
            SceneObject actor;
            actor.name=command.actor_blob.name;
            actor.position=command.actor_blob.position;
            actor.node.asset=command.actor_blob.node.asset;
            actor.size=1.8f;
            actor.mass=80.f;
            actor.color=0x48b8e4u;
            std::uint64_t top=0;
            for(auto const& entity:next.objects)
                top=std::max(top,entity.node.id);
            if(top==std::numeric_limits<std::uint64_t>::max())
                throw std::overflow_error("Scene entity IDs exhausted");
            actor.node.id=top+1;
            created_entity_id=actor.node.id;
            next.objects.push_back(std::move(actor));
            player_character::add_character_components(
                next,created_entity_id,command.flag,
                player_character::MotorPreset::NewBlueprint);
            if(!command.text.empty())
                visual_prefab::bind(next,created_entity_id,command.text);
            changed=true;
            break;
        }
        case EditorCommandKind::bind_visual_prefab: {
            if(next.version!=3)
                throw std::invalid_argument("Visual prefab binding requires Scene V3");
            if(visual_prefab::reference(next,command.entity_id)!=command.text) {
                visual_prefab::bind(next,command.entity_id,command.text);
                changed=true;
            }
            break;
        }
        case EditorCommandKind::apply_collider_document:
        case EditorCommandKind::apply_player_blueprint_document: {
            if(next.version!=3 || !command.authored_document ||
               command.authored_document->version!=3)
                throw std::invalid_argument("Native composite requires Scene V3");
            auto const& prepared=*command.authored_document;
            if(prepared.objects.size()!=next.objects.size())
                throw std::invalid_argument("Composite cannot alter entity count");
            std::unordered_set<std::uint64_t> allowed{command.entity_id};
            if(command.kind==EditorCommandKind::apply_player_blueprint_document) {
                for(std::size_t depth=0;depth<next.objects.size();++depth) {
                    bool foundChild=false;
                    for(auto const& actor:next.objects)
                        if(allowed.count(actor.node.parent) &&
                           allowed.insert(actor.node.id).second)
                            foundChild=true;
                    if(!foundChild)break;
                }
            }
            for(std::size_t i=0;i<next.objects.size();++i)
                if(next.objects[i].node.id!=prepared.objects[i].node.id)
                    throw std::invalid_argument("Composite changed entity IDs");
            auto protected_document=prepared;
            for(std::size_t i=0;i<next.objects.size();++i)
                if(allowed.count(next.objects[i].node.id))
                    protected_document.objects[i]=next.objects[i];
            auto outside=[&](Scene const& scene,
                              std::unordered_set<std::uint64_t> const& owners) {
                std::vector<std::tuple<std::uint64_t,std::string,
                                       std::uint32_t,std::string>> items;
                for(auto const& component:scene.components) {
                    if(owners.count(component.entity_id))continue;
                    auto payload=component.payload;
                    // Auto-possess may clear a startup flag on other Pawns.
                    // Only the designated byte can change outside the subtree.
                    if(command.kind==EditorCommandKind::apply_player_blueprint_document) {
                        auto const flag=component.type==player_character::pawn_type?4:
                            component.type==player_blueprint::controller_type?8:
                            std::size_t(-1);
                        if(flag!=std::size_t(-1)) {
                            auto found=std::find_if(next.components.begin(),
                                next.components.end(),[&](SceneComponentBlob const& c) {
                                    return c.entity_id==component.entity_id &&
                                           c.type==component.type &&
                                           c.version==component.version;
                                });
                            if(found!=next.components.end() &&
                               payload.size()==found->payload.size() &&
                               flag<payload.size())
                                payload[flag]=found->payload[flag];
                        }
                    }
                    items.emplace_back(component.entity_id,component.type,
                                       component.version,std::move(payload));
                }
                std::sort(items.begin(),items.end());
                return items;
            };
            if(outside(prepared,allowed)!=outside(next,allowed))
                throw std::invalid_argument("Composite modified unrelated components");
            protected_document.components=next.components;
            if(serialize_scene_v3(protected_document)!=serialize_scene_v3(next))
                throw std::invalid_argument("Composite modified scene metadata");
            changed=serialize_scene_v3(prepared)!=serialize_scene_v3(next);
            if(changed)next=prepared;
            break;
        }
        case EditorCommandKind::instantiate_prefab: {
            if(next.version!=3)
                throw std::invalid_argument("Prefab commands require Scene V3");
            if(!command.prefab_document)
                throw std::invalid_argument("Prefab template must be provided by native editor");
            validate_vector(command.value);
            auto const root=editor_tools::instantiate_prefab(
                next,*command.prefab_document,
                {command.value[0],command.value[1],command.value[2]},
                command.related_entity_id);
            created_entity_id=next.objects[root].node.id;
            changed=true;
            break;
        }
        case EditorCommandKind::duplicate_actor:
            if(next.version!=3)
                throw std::invalid_argument("Duplication requires Scene V3");
            created_entity_id=next.objects[
                editor_tools::duplicate(next,index)].node.id;
            changed=true;
            break;
        case EditorCommandKind::delete_actor:
            if(next.version!=3)
                throw std::invalid_argument("Deletion requires Scene V3");
            editor_tools::delete_subtree(next,index);
            changed=true;
            break;
        case EditorCommandKind::rename:
            validate_name(command.text);
            if(found->name!=command.text) {
                found->name=command.text;
                changed=true;
            }
            break;
        case EditorCommandKind::set_position:
            validate_vector(command.value);
            if(found->position.x!=command.value[0] ||
               found->position.y!=command.value[1] ||
               found->position.z!=command.value[2]) {
                found->position={command.value[0],command.value[1],command.value[2]};
                changed=true;
            }
            break;
        case EditorCommandKind::set_rotation:
            validate_vector(command.value);
            if(found->node.rotation.x!=command.value[0] ||
               found->node.rotation.y!=command.value[1] ||
               found->node.rotation.z!=command.value[2]) {
                found->node.rotation={command.value[0],command.value[1],command.value[2]};
                changed=true;
            }
            break;
        case EditorCommandKind::set_scale:
            validate_vector(command.value);
            if(command.value[0]<=0.f || command.value[1]<=0.f ||
               command.value[2]<=0.f)
                throw std::invalid_argument("Scale must be positive");
            if(found->node.scale.x!=command.value[0] ||
               found->node.scale.y!=command.value[1] ||
               found->node.scale.z!=command.value[2]) {
                found->node.scale={command.value[0],command.value[1],command.value[2]};
                changed=true;
            }
            break;
        case EditorCommandKind::set_size:
            if(!std::isfinite(command.value[0]) ||
               command.value[0]<=0.f || command.value[0]>1.e6f)
                throw std::invalid_argument("Invalid authored actor size");
            if(found->size!=command.value[0]) {
                found->size=command.value[0];
                changed=true;
            }
            break;
        case EditorCommandKind::set_asset:
            if(command.text.size()>512 ||
               command.text.find("..")!=std::string::npos ||
               command.text.find('\\')!=std::string::npos ||
               command.text.find(':')!=std::string::npos ||
               (!command.text.empty() && command.text.front()=='/'))
                throw std::invalid_argument("Invalid VFS asset reference");
            if(found->node.asset!=command.text) {
                found->node.asset=command.text;
                changed=true;
            }
            break;
        case EditorCommandKind::set_mass:
            if(!std::isfinite(command.value[0]) ||
               command.value[0]<0.f || command.value[0]>1.e9f)
                throw std::invalid_argument("Vehicle mass must be in [0, 1e9] kg");
            if(found->mass!=command.value[0]) {
                found->mass=command.value[0];
                changed=true;
            }
            break;
        case EditorCommandKind::set_collision:
            if(found->node.collision!=command.flag) {
                found->node.collision=command.flag;
                changed=true;
            }
            break;
        case EditorCommandKind::set_visibility:
            if(found->node.visible!=command.flag) {
                found->node.visible=command.flag;
                changed=true;
            }
            break;
        case EditorCommandKind::assign_material: {
            auto const old=editor_tools::actor_material(next,index);
            if(old!=command.text) {
                if(command.text.empty())
                    editor_tools::clear_actor_material(next,index);
                else
                    editor_tools::assign_actor_material(next,index,command.text);
                changed=true;
            }
            break;
        }
        case EditorCommandKind::create_component: {
            auto const& incoming=command.component_blob;
            if(incoming.entity_id!=command.entity_id ||
               incoming.type.empty() || !incoming.version ||
               incoming.payload.size()>1048576u)
                throw std::invalid_argument("Invalid component create payload");
            if(!validate_scene_component_blob(incoming))
                throw std::invalid_argument("Provider rejected component create");
            if(std::any_of(next.components.begin(),next.components.end(),
               [&](SceneComponentBlob const& component) {
                   return component.entity_id==incoming.entity_id &&
                          component.type==incoming.type;
               }))
                throw std::invalid_argument("Component already exists on target");
            next.components.push_back(incoming);
            changed=true;
            break;
        }
        case EditorCommandKind::replace_component: {
            // Trusted native Details may replace an opaque payload, but it
            // cannot silently change the entity, type or schema version.
            auto const& incoming=command.component_blob;
            if(incoming.entity_id!=command.entity_id || incoming.type.empty() ||
               !incoming.version || incoming.payload.size()>1048576u ||
               !validate_scene_component_blob(incoming))
                throw std::invalid_argument("Invalid component replacement");
            SceneComponentBlob* existing=nullptr;
            for(auto& item:next.components) {
                if(item.entity_id!=command.entity_id || item.type!=incoming.type)
                    continue;
                if(existing)throw std::invalid_argument("Ambiguous component replacement");
                existing=&item;
            }
            if(!existing)throw std::out_of_range("Component replacement target missing");
            if(existing->version!=incoming.version)
                throw std::invalid_argument("Component version migration requires explicit remove/create");
            if(existing->payload!=incoming.payload) {
                *existing=incoming;
                changed=true;
            }
            break;
        }
        case EditorCommandKind::remove_component: {
            if(command.component_type.empty() || !command.component_version)
                throw std::invalid_argument("Component removal requires type and version");
            auto foundComponent=next.components.end();
            for(auto it=next.components.begin();it!=next.components.end();++it) {
                if(it->entity_id!=command.entity_id ||
                   it->type!=command.component_type)continue;
                if(foundComponent!=next.components.end())
                    throw std::invalid_argument("Ambiguous duplicate component removal");
                foundComponent=it;
            }
            if(foundComponent==next.components.end())
                throw std::out_of_range("Component to remove not found");
            if(foundComponent->version!=command.component_version)
                throw std::invalid_argument("Component removal version conflict");
            next.components.erase(foundComponent);
            changed=true;
            break;
        }
        case EditorCommandKind::set_component_field: {
            // Resolve a value-only reflection schema for this specific type.
            // Never infer layout or let an unregistered opaque blob be written.
            auto const schema=scene_component_schema(command.component_type);
            if(!schema || command.component_version<schema->min_version ||
               command.component_version>schema->max_version)
                throw std::invalid_argument("Component schema or version unavailable");
            if(command.component_type.empty() || command.field_label.empty())
                throw std::invalid_argument("Component type and field are required");
            auto const field=std::find_if(
                schema->editor_fields.begin(),schema->editor_fields.end(),
                [&](SceneComponentField const& item) {
                    return item.label==command.field_label;
                });
            if(field==schema->editor_fields.end() ||
               std::count_if(schema->editor_fields.begin(),
                            schema->editor_fields.end(),
                            [&](SceneComponentField const& item) {
                                return item.label==command.field_label;
                            })!=1)
                throw std::invalid_argument("Component field not authorable or ambiguous");
            bool const integer=field->kind==SceneComponentFieldKind::UInt32;
            if(integer!=std::holds_alternative<std::uint32_t>(command.field_value))
                throw std::invalid_argument("Component scalar kind mismatch");
            if(!integer && !std::isfinite(std::get<float>(command.field_value)))
                throw std::invalid_argument("Component scalar must be finite");
            SceneComponentBlob* target=nullptr;
            for(auto& candidate:next.components) {
                if(candidate.entity_id!=command.entity_id ||
                   candidate.type!=command.component_type)continue;
                if(target)throw std::invalid_argument(
                    "Duplicate component type on entity is ambiguous");
                target=&candidate;
            }
            if(!target)throw std::out_of_range("Component absent on scene entity");
            if(target->version!=command.component_version)
                throw std::invalid_argument("Component version mismatch");
            auto const previous=read_scene_component_field(*target,*field);
            if(!previous)
                throw std::invalid_argument("Component payload does not contain field");
            if(*previous==command.field_value)break; // no history for a no-op
            if(!write_scene_component_field(*target,*field,command.field_value) ||
               !validate_scene_component_blob(*target))
                throw std::invalid_argument("Schema rejected component field update");
            changed=true;
            break;
        }
        default:
            throw std::invalid_argument("Unknown Editor Command kind");
        }
    }
    // Validate the final document before modifying scene/history. A failed
    // operation or validation rolls the entire batch back automatically.
    if(changed) {
        validate_scene(next);
        auto const selected_id=selection_>=0 &&
            std::size_t(selection_)<scene_.objects.size()?
            scene_.objects[std::size_t(selection_)].node.id:std::uint64_t{0};
        history_.record(scene_,selection_<0?0:std::size_t(selection_));
        recordAuthoringChange();
        scene_=std::move(next);
        if(selected_id) {
            auto const selected=std::find_if(scene_.objects.begin(),scene_.objects.end(),
                [selected_id](SceneObject const& o){return o.node.id==selected_id;});
            selection_=selected==scene_.objects.end()?-1:
                int(selected-scene_.objects.begin());
        }
        dirty_=true;
        ++scene_api_revision_;
        updateAll();
        if(scriptConsole_) {
            QJsonObject event;
            event.insert("revision",QString::number(scene_api_revision_));
            event.insert("operationCount",int(batch.operations.size()));
            scriptConsole_->emitExtensionEvent(
                "northstar.editor.scene.changed",
                QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact)));
        }
    }
    return {changed,scene_api_revision_,
            changed?static_cast<std::uint32_t>(batch.operations.size()):0u,
            "transaction",created_entity_id};
}
} // namespace northstarcpp::editor
