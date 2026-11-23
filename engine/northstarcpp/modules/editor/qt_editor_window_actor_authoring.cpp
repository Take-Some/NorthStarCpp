#include "qt_editor_window.hpp"
#include <northstarcpp/character_appearance.hpp>
#include "qt_scene_loading_dialog.hpp"
#include <QEventLoop>
#include <QProgressBar>
#include <QStatusBar>
#include <QStackedWidget>
#include "../shared/console_diagnostics.hpp"
#include "qt_editor_scene_api.hpp"
#include "qt_editor_asset_transactions.hpp"
#include "qt_editor_script_console.hpp"
#include "qt_character_model_picker.hpp"
#include "qt_place_actors_panel.hpp"
#include "../render/shared/lighting/render_light_components.hpp"
#include <northstarcpp/scene_camera_actor.hpp>
#include <northstarcpp/scene_pawn.hpp>
#include <northstarcpp/player_controller.hpp>
#include "qt_actor_tree_widget.hpp"
#include "qt_editor_window_paths.hpp"
#include "qt_native_ui_preview.hpp"
#include "qt_play_surface.hpp"
#include "qt_inspector_scroll.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "qt_editor_viewport.hpp"
#include "qt_content_browser.hpp"
#include "qt_content_drawer.hpp"
#include <northstarcpp/sky_project_config.hpp>
#include "qt_camera_studio.hpp"
#include "qt_asset_preview_dialog.hpp"
#include "qt_material_asset_dialog.hpp"
#include "qt_prefab_preview.hpp"
#include "editor_prefab.hpp"
#include "qt_material_authoring.hpp"
#include "diagnostics/qt_asset_warnings.hpp"
#include "qt_material_instances.hpp"
#include "qt_material_graph_editor.hpp"
#include "qt_material_gpu_preview.hpp"
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QAbstractItemView>
#include <northstarcpp/editor_asset_catalog.hpp>
#include <northstarcpp/scene_component_registry.hpp>
#include <northstarcpp/player_character_components.hpp>
#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/collision_mesh.hpp>
#include <northstarcpp/collision_hulls.hpp>
#include "qt_collision_project_settings.hpp"
#include <northstarcpp/geometry_scene.hpp>
#include <northstarcpp/provider_inspector.hpp>
#include <northstarcpp/skeletal_animation.hpp>
#include <QClipboard>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QImage>
#include <QPixmap>
#include <QCryptographicHash>
#include <QComboBox>
#include <QIcon>
#include <QProcess>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QPointer>
#include <QRegularExpression>
#include <QCloseEvent>
#include <QDir>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QGroupBox>
#include <QDockWidget>
#include <QDropEvent>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMenu>
#include <QHeaderView>
#include <QHash>
#include <QSet>
#include <QMessageBox>
#include <QPlainTextEdit>
#include "qt_text_asset_editor.hpp"
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QVariantList>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QStyle>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QShortcut>
#include <QToolBar>
#include <QToolButton>
#include <QTabWidget>
#include <QSplitter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSizePolicy>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <QWidget>
#include <QVector3D>
#include <algorithm>
#include <vector>
#include <iterator>
#include <iostream>
#include <array>
#include <tuple>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
#include <string>
#include <sstream>

namespace northstarcpp::editor {
namespace fs=std::filesystem;
using namespace window_detail;
// Actor authoring commands are separated from window/layout orchestration.
void QtEditorWindow::renameSelected() {
    if(selection_<0 || std::size_t(selection_)>=scene_.objects.size())return;
    QTreeWidgetItemIterator it(outliner_);
    while(*it) {
        auto* item=*it;
        if(item->data(0,Qt::UserRole).toInt()==selection_) {
            for(auto* parent=item->parent();parent;parent=parent->parent())
                parent->setExpanded(true);
            outliner_->setCurrentItem(item);
            outliner_->scrollToItem(item,QAbstractItemView::EnsureVisible);
            outliner_->editItem(item,0); // F2 = immediate in-place edit as in UE.
            return;
        }
        ++it;
    }
    if(!outlinerSearch_->text().isEmpty()) {
        outlinerSearch_->clear();
        renameSelected();
    }
}
void QtEditorWindow::duplicateSelected() {
    bool const hasPrimary=selection_>=0 &&
        std::size_t(selection_)<scene_.objects.size();
    if(!hasPrimary && selectedActorIds_.empty())return;
    if(scene_.version==3) {
        std::vector<std::uint64_t> sources;
        std::unordered_set<std::uint64_t> original;
        for(auto const& object:scene_.objects) {
            original.insert(object.node.id);
            if(selectedActorIds_.empty()?
                (hasPrimary && object.node.id==
                    scene_.objects[std::size_t(selection_)].node.id):
                selectedActorIds_.count(object.node.id)>0)
                sources.push_back(object.node.id);
        }
        if(sources.empty())return;
        if(sources.size()>128) {
            log("Duplication exceeds one atomic 128-actor transaction");
            return;
        }
        EditorCommandBatch batch;
        batch.expected_revision=scene_api_revision_;
        for(auto id:sources) {
            EditorCommand command;
            command.kind=EditorCommandKind::duplicate_actor;
            command.entity_id=id;
            batch.operations.push_back(std::move(command));
        }
        try {
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            if(!service->execute(batch).changed)return;
        }catch(std::exception const& e) {
            log("Duplication rejected: "+from8(e.what()));
            return;
        }
        std::unordered_set<std::uint64_t> created;
        for(auto const& object:scene_.objects)
            if(!original.count(object.node.id))
                created.insert(object.node.id);
        if(created.empty())return;
        selectedActorIds_=std::move(created);
        for(std::size_t i=0;i<scene_.objects.size();++i)
            if(selectedActorIds_.count(scene_.objects[i].node.id)) {
                selection_=int(i);
                break;
            }
        updateOutliner();
        chooseObject(selection_,true);
        return;
    }
    if(selectedActorIds_.size()<=1) {
        int next=-1;
        editScene([this,&next](Scene& scene) {
            next=int(editor_tools::duplicate(scene,std::size_t(selection_)));
        });
        if(next>=0)chooseObject(next);
        return;
    }
    // One transaction: Ctrl+D on N actors must be undone in ONE Ctrl+Z.
    // Actor identity is stable even as append reallocates scene.objects.
    std::vector<std::uint64_t> sourceIds;
    for(auto const& object:scene_.objects)
        if(selectedActorIds_.count(object.node.id))
            sourceIds.push_back(object.node.id);
    std::unordered_set<std::uint64_t> created;
    editScene([&](Scene& scene) {
        for(auto const id:sourceIds) {
            auto it=std::find_if(scene.objects.begin(),scene.objects.end(),
                [id](SceneObject const& o){return o.node.id==id;});
            if(it==scene.objects.end())continue;
            auto const index=std::size_t(it-scene.objects.begin());
            auto const duplicated=editor_tools::duplicate(scene,index);
            created.insert(scene.objects[duplicated].node.id);
        }
    });
    if(created.empty())return;
    bool found=false;
    for(auto const& object:scene_.objects)
        if(created.count(object.node.id)){found=true;break;}
    if(!found)return; // Edit failed validation; preserve original selection.
    selectedActorIds_=std::move(created);
    for(std::size_t i=0;i<scene_.objects.size();++i)
        if(selectedActorIds_.count(scene_.objects[i].node.id)) {
            selection_=int(i);break;
        }
    updateOutliner();
    chooseObject(selection_,true);
}
void QtEditorWindow::deleteSelected() {
    bool const hasPrimary=selection_>=0 &&
        std::size_t(selection_)<scene_.objects.size();
    if(!hasPrimary && selectedActorIds_.empty())return;
    auto targets=selectedActorIds_;
    if(targets.empty())
        targets.insert(scene_.objects[std::size_t(selection_)].node.id);
    if(scene_.version==3) {
        std::unordered_map<std::uint64_t,std::uint64_t> parents;
        for(auto const& object:scene_.objects)
            parents.emplace(object.node.id,object.node.parent);
        EditorCommandBatch batch;
        batch.expected_revision=scene_api_revision_;
        for(auto const& object:scene_.objects) {
            if(!targets.count(object.node.id))continue;
            bool hasSelectedAncestor=false;
            auto parent=object.node.parent;
            for(std::size_t depth=0;parent && depth<scene_.objects.size();++depth) {
                if(targets.count(parent)){hasSelectedAncestor=true;break;}
                auto it=parents.find(parent);
                if(it==parents.end())break;
                parent=it->second;
            }
            if(hasSelectedAncestor)continue;
            EditorCommand command;
            command.kind=EditorCommandKind::delete_actor;
            command.entity_id=object.node.id;
            batch.operations.push_back(std::move(command));
        }
        if(batch.operations.empty())return;
        if(batch.operations.size()>128) {
            log("Deletion exceeds one atomic 128-actor transaction");
            return;
        }
        try {
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            if(service->execute(batch).changed) {
                selectedActorIds_.clear();
                selection_=-1;
                updateAll();
            }
        }catch(std::exception const& e) {
            log("Deletion rejected: "+from8(e.what()));
        }
        return;
    }
    editScene([targets](Scene& scene) {
        // Delete subtrees only once. If parent and child are both selected,
        // the first deletion removes both; later lookups skip missing IDs.
        for(auto const id:targets) {
            auto it=std::find_if(scene.objects.begin(),scene.objects.end(),
                [id](SceneObject const& o){return o.node.id==id;});
            if(it!=scene.objects.end())
                editor_tools::delete_subtree(scene,
                    std::size_t(it-scene.objects.begin()));
        }
    },-1);
    // updateOutliner prunes dangling selection IDs.
}
void QtEditorWindow::setSelectedVisibility(bool visible) {
    auto targets=selectedActorIds_;
    if(targets.empty() && selection_>=0 &&
       std::size_t(selection_)<scene_.objects.size())
        targets.insert(scene_.objects[std::size_t(selection_)].node.id);
    if(targets.empty())return;
    // Keep legacy v1/v2 scenes on their historical authoring path until
    // stable IDs have been promoted and verified.
    if(scene_.version<3) {
        bool changed=false;
        for(auto const& o:scene_.objects)
            if(targets.count(o.node.id) && o.node.visible!=visible)
                changed=true;
        if(changed)editScene([targets,visible](Scene& scene) {
            for(auto& o:scene.objects)
                if(targets.count(o.node.id))o.node.visible=visible;
        });
        return;
    }
    EditorCommandBatch batch;
    batch.expected_revision=scene_api_revision_;
    for(auto const& object:scene_.objects) {
        if(!targets.count(object.node.id) ||
           object.node.visible==visible)continue;
        if(!object.node.id) {
            log("Visibility requires a stable nonzero actor ID");
            return;
        }
        EditorCommand command;
        command.kind=EditorCommandKind::set_visibility;
        command.entity_id=object.node.id;
        command.flag=visible;
        batch.operations.push_back(command);
    }
    if(batch.operations.empty())return;
    // Command batches are intentionally bounded and atomic. Never split a
    // multi-selection into multiple unrelated Undo checkpoints.
    if(batch.operations.size()>128) {
        log("Visibility selection exceeds one 128-actor transaction");
        return;
    }
    try {
        auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
            "engine.editor.commands",api::ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Commands unavailable");
        service->execute(batch);
    }catch(std::exception const& e) {
        log("Visibility transaction rejected: "+from8(e.what()));
    }
}
void QtEditorWindow::moveSelectedToLayer(QString const& layer) {
    auto targets=selectedActorIds_;
    if(targets.empty() && selection_>=0 &&
       std::size_t(selection_)<scene_.objects.size())
        targets.insert(scene_.objects[std::size_t(selection_)].node.id);
    if(targets.empty())return;
    std::string const target=layer.toUtf8().toStdString();
    bool const known=target=="Default" ||
        std::any_of(scene_.layers.begin(),scene_.layers.end(),
            [&](SceneLayer const& item){return item.name==target;});
    if(!known)return;
    bool changed=false;
    for(auto const& o:scene_.objects)
        if(targets.count(o.node.id) && o.node.layer!=target)changed=true;
    if(!changed)return;
    if(scene_.version<3) {
        editScene([targets,target](Scene& scene) {
            for(auto& o:scene.objects)
                if(targets.count(o.node.id))o.node.layer=target;
        });
        return;
    }
    EditorCommandBatch batch;
    batch.expected_revision=scene_api_revision_;
    for(auto const& object:scene_.objects) {
        if(!targets.count(object.node.id) || object.node.layer==target)continue;
        EditorCommand command;
        command.kind=EditorCommandKind::set_layer;
        command.entity_id=object.node.id;
        command.text=target;
        batch.operations.push_back(std::move(command));
    }
    if(batch.operations.empty())return;
    if(batch.operations.size()>128) {
        log("Layer selection exceeds one atomic 128-actor transaction");
        return;
    }
    try {
        auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
            "engine.editor.commands",api::ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Commands unavailable");
        service->execute(batch);
    }catch(std::exception const& e) {
        log("Layer assignment rejected: "+from8(e.what()));
    }
}
void QtEditorWindow::selectChildren() {
    if(selectedActorIds_.empty())return;
    auto withChildren=selectedActorIds_;
    bool grown=true;
    while(grown) {
        grown=false;
        for(auto const& o:scene_.objects)
            if(o.node.parent && withChildren.count(o.node.parent))
                grown|=withChildren.insert(o.node.id).second;
    }
    selectedActorIds_=std::move(withChildren);
    updateOutliner();
    updateInspector();
    statusBar()->showMessage(
        QString("%1 actors selected, including descendants")
            .arg(selectedActorIds_.size()),3500);
}
void QtEditorWindow::editScene(std::function<void(Scene&)> change,int selectedAfter) {
    try {
        Scene next=scene_;
        change(next);
        validate_scene(next);
        history_.record(scene_,selection_<0?0:std::size_t(selection_));
        recordAuthoringChange();
        scene_=std::move(next);
        if(selectedAfter>=-1)selection_=selectedAfter;
        if(std::size_t(std::max(selection_,0))>=scene_.objects.size())selection_=-1;
        dirty_=true;++scene_api_revision_;updateAll();
    } catch(std::exception const& e) {
        log("Edit rejected: "+from8(e.what()));
    }
}
void QtEditorWindow::instantiatePrefab(
    QString const& reference,QVector3D position) {
    if(file_.empty()) {
        log("Open or save a project scene before inserting a prefab.");
        return;
    }
    try {
        // Decode and validate Scene V3 before the authoring transaction.
        // Instantiation preserves all descendants, layers, components and
        // relative transforms instead of placing a placeholder model.
        auto const prefab=prefab_preview::load(
            native(folderRoot(file_)),utf8(reference));
        int created=-1;
        if(scene_.version==3) {
            auto const root=std::find_if(prefab.objects.begin(),prefab.objects.end(),
                [](SceneObject const& actor){return actor.node.parent==0;});
            if(root==prefab.objects.end())
                throw std::invalid_argument("Prefab has no hierarchy root");
            auto const rootOffset=std::size_t(root-prefab.objects.begin());
            auto const countBefore=scene_.objects.size();
            EditorCommand command;
            command.kind=EditorCommandKind::instantiate_prefab;
            command.value={position.x(),position.y(),position.z()};
            command.prefab_document=std::make_shared<Scene>(prefab);
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            if(service->execute({{std::move(command)},scene_api_revision_}).changed)
                created=int(countBefore+rootOffset);
        }else {
            editScene([&](Scene& target) {
                editor_tools::promote_to_v3(target);
                created=static_cast<int>(editor_tools::instantiate_prefab(
                    target,prefab,{position.x(),position.y(),position.z()}));
            });
        }
        if(created>=0 && static_cast<std::size_t>(created)<scene_.objects.size()) {
            chooseObject(created);
            log(QString("Instantiated prefab %1 (%2 actors)")
                .arg(reference).arg(prefab.objects.size()));
        }
    } catch(std::exception const& error) {
        log("Prefab insertion rejected: "+from8(error.what()));
    }
}

// One authoritative scene placement path for the palette, toolbar and drops.
void QtEditorWindow::placeActorById(QString const& id,QVector3D position) {
    if(!std::isfinite(position.x()) || !std::isfinite(position.y()) ||
       !std::isfinite(position.z())) {
        log("Place Actors: rejected non-finite drop position");
        return;
    }
    auto const countBefore=scene_.objects.size();
    if(id.startsWith("geometry.")) {
        const auto type=id.mid(9);
        NorthStarGeometryRequest request{sizeof(NorthStarGeometryRequest),
                                         NORTHSTAR_GEOMETRY_SOLID,0,0,
                                         0.f,0.f,0,0};
        QString label;
        if(type=="cube")label="Cube";
        else if(type=="cylinder") {label="Cylinder";request.shape=3;}
        else if(type=="ellipsoid") {label="Ellipsoid";request.shape=4;}
        else if(type=="ring") {
            label="Ring";request.kind=NORTHSTAR_GEOMETRY_RING;
            request.a=.65f;request.b=.24f;request.u=24;
        } else if(type=="torus") {
            label="Torus";request.kind=NORTHSTAR_GEOMETRY_TORUS;
            request.a=.65f;request.b=.24f;
            request.u=24;request.v=12;
        }
        if(label.isEmpty()){log("Unknown geometry actor: "+id);return;}
        createProceduralActor(label,request,position);
    } else if(id=="gameplay.player_blueprint" || id=="gameplay.character") {
        auto const project=file_.empty()?asset_paths::executable_dir():file_.parent_path();
        auto const model=player_editor::choose_model(this,project);
        if(!model)return;
        int created=-1;
        if(scene_.version==3) {
            bool const local=!scene_pawn::local_index(scene_).has_value();
            EditorCommand command;
            command.kind=id=="gameplay.player_blueprint"?
                EditorCommandKind::create_player_blueprint:
                EditorCommandKind::create_character;
            command.actor_blob.name=local?"PlayerCharacter":
                id=="gameplay.player_blueprint"?"CharacterBlueprint":"Character";
            command.actor_blob.position={
                position.x(),position.y(),position.z()};
            command.actor_blob.node.asset=model->asset;
            command.text=model->prefab;
            command.flag=local;
            try {
                auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                    "engine.editor.commands",api::ApiContext::editor);
                if(!service)throw std::runtime_error("Editor Commands unavailable");
                auto const receipt=service->execute({{std::move(command)},
                                                       scene_api_revision_});
                if(receipt.changed && receipt.created_entity_id) {
                    auto const found=std::find_if(scene_.objects.begin(),
                        scene_.objects.end(),[&](SceneObject const& actor) {
                            return actor.node.id==receipt.created_entity_id;
                        });
                    if(found!=scene_.objects.end())
                        created=int(found-scene_.objects.begin());
                }
            }catch(std::exception const& e) {
                log("Character placement rejected: "+from8(e.what()));
            }
        } else {
        editScene([&](Scene& scene) {
            editor_tools::promote_to_v3(scene);
            bool const local=!scene_pawn::local_index(scene).has_value();
            Vector3 const spawn{position.x(),position.y(),position.z()};
            if(id=="gameplay.player_blueprint") {
                player_blueprint::Mesh visual;
                visual.prefab=model->prefab;
                auto const result=player_blueprint::create(scene,
                    local?"PlayerCharacter":"CharacterBlueprint",
                    spawn,model->asset,local,visual);
                created=static_cast<int>(gameplay::entity_index(scene,result.pawn).value());
                return;
            }
            if(scene.objects.size()>=max_scene_objects)
                throw std::runtime_error("Scene actor limit reached");
            std::uint64_t maxId=0;
            for(auto const& actor:scene.objects)maxId=std::max(maxId,actor.node.id);
            if(maxId==std::numeric_limits<std::uint64_t>::max())
                throw std::runtime_error("Scene entity IDs exhausted");
            SceneObject actor;
            actor.name=local?"PlayerCharacter":"Character";
            actor.position=spawn;
            actor.size=1.8f;actor.color=0x48b8e4u;actor.mass=80.f;
            actor.node.id=maxId+1;
            actor.node.asset=model->asset;
            scene.objects.push_back(std::move(actor));
            player_character::add_character_components(scene,maxId+1,local,
                player_character::MotorPreset::NewBlueprint);
            if(!model->prefab.empty())
                visual_prefab::bind(scene,maxId+1,model->prefab);
            created=int(scene.objects.size()-1);
        });
        }
        if(created>=0 && scene_.objects.size()>countBefore)chooseObject(created);
    } else {
        SceneComponentBlob component;
        QString label;
        float verticalOffset=0.f;
        if(id=="camera.free") {
            label="CameraActor";verticalOffset=1.6f;
            component.type=scene_camera::type;
            component.version=scene_camera::version;
            component.payload=scene_camera::encode({});
        } else if(id=="light.point" || id=="light.spot" ||
                  id=="light.directional" || id=="light.sky") {
            const auto kind=id=="light.point"?render::LightKind::Point:
                            id=="light.spot"?render::LightKind::Spot:
                            id=="light.directional"?render::LightKind::Directional:
                            render::LightKind::Sky;
            label=id=="light.point"?"PointLight":
                  id=="light.spot"?"SpotLight":
                  id=="light.directional"?"DirectionalLight":"SkyLight";
            verticalOffset=kind==render::LightKind::Sky?0.f:2.5f;
            component.type="engine.render.light";
            component.version=2;
            component.payload=render::encode_scene_light(
                render::default_scene_light(kind));
        } else if(id.startsWith("component.")) {
            const auto type=id.mid(10).toStdString();
            auto const schema=scene_component_schema(type);
            if(!schema) {log("Component provider unavailable: "+id);return;}
            std::size_t bytes=0;
            for(auto const& field:schema->editor_fields)
                bytes=std::max(bytes,std::size_t(field.offset)+4);
            if(bytes>4096) {
                log("Component default payload exceeds editor limit: "+id);
                return;
            }
            component.type=type;
            component.version=schema->min_version;
            component.payload.assign(bytes,'\0');
            label=id.mid(10).section('.',-1);
        } else {
            log("Unknown placeable actor: "+id);
            return;
        }
        if(!validate_scene_component_blob(component)) {
            log("Provider rejected default component: "+id);
            return;
        }
        int created=-1;
        if(scene_.version==3) {
            std::uint64_t id=0;
            for(auto const& object:scene_.objects)
                id=std::max(id,object.node.id);
            if(id==std::numeric_limits<std::uint64_t>::max())
                throw std::overflow_error("Scene entity IDs exhausted");
            ++id;
            SceneObject actor;
            actor.name=label.toStdString();
            actor.position={position.x(),position.y()+verticalOffset,position.z()};
            actor.size=.32f;
            actor.mass=0.f;
            actor.node.id=id;
            actor.node.collision=false;
            component.entity_id=id;
            EditorCommand create;
            create.kind=EditorCommandKind::create_actor;
            create.entity_id=id;
            create.actor_blob=std::move(actor);
            EditorCommand attach;
            attach.kind=EditorCommandKind::create_component;
            attach.entity_id=id;
            attach.component_blob=component;
            try {
                auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                    "engine.editor.commands",api::ApiContext::editor);
                if(!service)throw std::runtime_error("Editor Commands unavailable");
                if(service->execute({{std::move(create),std::move(attach)},
                                      scene_api_revision_}).changed)
                    created=int(countBefore);
            }catch(std::exception const& e) {
                log("Place Actors transaction rejected: "+from8(e.what()));
            }
        } else {
        editScene([&](Scene& scene) {
            editor_tools::promote_to_v3(scene);
            if(scene.objects.size()>=max_scene_objects)
                throw std::runtime_error("Scene actor limit reached");
            std::uint64_t highest=0;
            for(auto const& actor:scene.objects)
                highest=std::max(highest,actor.node.id);
            if(highest==std::numeric_limits<std::uint64_t>::max())
                throw std::runtime_error("Scene entity IDs exhausted");
            SceneObject actor;
            actor.name=label.toStdString();
            actor.position={position.x(),position.y()+verticalOffset,position.z()};
            actor.size=.32f;
            actor.mass=0.f;
            actor.node.id=highest+1;
            actor.node.collision=false;
            component.entity_id=highest+1;
            scene.objects.push_back(std::move(actor));
            scene.components.push_back(component);
            created=int(scene.objects.size()-1);
        });
        }
        if(created>=0 && scene_.objects.size()>countBefore)chooseObject(created);
    }
    if(scene_.objects.size()>countBefore) {
        if(placeActors_)placeActors_->recordPlaced(id);
        log("Place Actors: "+id);
    }
}

void QtEditorWindow::createActor(QString const& asset,QVector3D point) {
    if(!asset.isEmpty()) {
        if(!safe_virtual_path(utf8(asset))) {
            log("Rejected unsafe asset reference: "+asset);return;
        }
        if(!isMesh(asset)) {
            log("Only native YDD/YDR or optional OBJ geometry may be placed.");
            return;
        }
        if(file_.empty()) {
            log("Save or open a project scene before placing file-based assets.");
            return;
        }
        // Engine VFS resolves project-local models before sharedAssets.
        // A pistol YDD may be shared; its real file need not be copied into
        // every project's Content folder.
        auto const fileRef=asset.section('@',0,0);
        auto const local=QDir(folderRoot(file_)).filePath(fileRef);
        auto const shared=QDir(qpath(sharedMaterialRoot())).filePath(fileRef);
        if(!QFileInfo::exists(local) && !QFileInfo::exists(shared)) {
            log("Model absent from project assets and sharedAssets: "+asset);
            return;
        }
    }
    if(scene_.version==3) {
        SceneObject actor;
        actor.name=asset.isEmpty()?"Cube":
            utf8(QFileInfo(asset).completeBaseName().left(80));
        if(actor.name.empty())actor.name="Mesh";
        actor.position={point.x(),point.y(),point.z()};
        actor.mass=0.f;
        actor.node.asset=utf8(asset);
        EditorCommand command;
        command.kind=EditorCommandKind::create_actor;
        command.actor_blob=std::move(actor);
        auto const index=scene_.objects.size();
        try {
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            if(service->execute({{command},scene_api_revision_}).changed)
                chooseObject(int(index));
        }catch(std::exception const& e) {
            log("Actor creation rejected: "+from8(e.what()));
        }
        return;
    }
    int after=-1;
    editScene([&](Scene& scene) {
        editor_tools::promote_to_v3(scene);
        if(scene.objects.size()>=max_scene_objects)
            throw std::runtime_error("Scene actor limit reached");
        SceneObject o;
        o.name=asset.isEmpty()?"Cube":utf8(QFileInfo(asset).completeBaseName().left(80));
        if(o.name.empty())o.name="Mesh";
        o.position={point.x(),point.y(),point.z()};
        o.mass=0.f;
        o.node.asset=utf8(asset);
        std::uint64_t id=0;
        for(auto const& existing:scene.objects)id=std::max(id,existing.node.id);
        if(id==std::numeric_limits<std::uint64_t>::max())
            throw std::runtime_error("Entity ID range exhausted");
        o.node.id=id+1;
        scene.objects.push_back(std::move(o));
        after=int(scene.objects.size()-1);
    });
    if(after>=0)chooseObject(after);
}
void QtEditorWindow::createProceduralActor(
    QString const& title,NorthStarGeometryRequest request,QVector3D point) {
    if(scene_.version==3) {
        std::uint64_t id=0;
        for(auto const& object:scene_.objects)id=std::max(id,object.node.id);
        if(id==std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("Scene entity IDs exhausted");
        ++id;
        SceneObject actor;
        actor.name=utf8(title);
        actor.position={point.x(),point.y(),point.z()};
        actor.mass=0.f;
        actor.node.id=id;
        EditorCommand create;
        create.kind=EditorCommandKind::create_actor;
        create.entity_id=id;
        create.actor_blob=std::move(actor);
        EditorCommand attach;
        attach.kind=EditorCommandKind::create_component;
        attach.entity_id=id;
        auto const index=scene_.objects.size();
        try {
            attach.component_blob=make_geometry_primitive_component(id,request);
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            if(service->execute({{std::move(create),std::move(attach)},
                                  scene_api_revision_}).changed)
                chooseObject(int(index));
        }catch(std::exception const& e) {
            log("Procedural actor creation rejected: "+from8(e.what()));
        }
        return;
    }
    int created=-1;
    editScene([&](Scene& scene) {
        editor_tools::promote_to_v3(scene);
        if(scene.objects.size()>=max_scene_objects)
            throw std::runtime_error("Scene actor limit reached");
        SceneObject actor;
        actor.name=utf8(title);
        actor.position={point.x(),point.y(),point.z()};
        actor.mass=0.f;
        actor.node.asset.clear();
        for(auto const& previous:scene.objects)
            actor.node.id=std::max(actor.node.id,previous.node.id);
        if(actor.node.id==std::numeric_limits<std::uint64_t>::max())
            throw std::runtime_error("Entity ID range exhausted");
        ++actor.node.id;
        auto const entity=actor.node.id;
        scene.objects.push_back(std::move(actor));
        scene.components.push_back(
            make_geometry_primitive_component(entity,request));
        created=int(scene.objects.size()-1);
    });
    if(created>=0)chooseObject(created);
}
} // namespace northstarcpp::editor
