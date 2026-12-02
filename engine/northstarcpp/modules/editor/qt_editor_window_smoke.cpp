#include "qt_editor_window.hpp"
#include "../shared/console_diagnostics.hpp"
#include <cstring>
#include "qt_editor_script_console.hpp"
#include "qt_editor_keyboard_shortcuts.hpp"
#include "qt_editor_command_palette.hpp"
#include "qt_place_actors_panel.hpp"
#include <northstarcpp/scene_camera_actor.hpp>
#include <northstarcpp/camera.hpp>
#include "../render/shared/lighting/render_light_components.hpp"
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QListWidget>
#include <northstarcpp/player_character_components.hpp>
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
#include "qt_editor_viewport_stress.hpp"
#include "qt_content_browser.hpp"
#include "qt_camera_studio.hpp"
#include "qt_asset_preview_dialog.hpp"
#include "qt_material_asset_dialog.hpp"
#include "qt_prefab_preview.hpp"
#include "editor_prefab.hpp"
#include "editor_visual_prefab.hpp"
#include "qt_material_authoring.hpp"
#include "diagnostics/qt_asset_warnings.hpp"
#include "qt_material_instances.hpp"
#include "qt_material_graph_editor.hpp"
#include "qt_material_gpu_preview.hpp"
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QAbstractItemView>
#include <northstarcpp/editor_asset_catalog.hpp>
#include <northstarcpp/assets.hpp>
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/scene_component_registry.hpp>
#include <northstarcpp/geometry_scene.hpp>
#include <northstarcpp/provider_inspector.hpp>
#include <northstarcpp/skeletal_animation.hpp>
#include <QClipboard>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QImage>
#include <QScreen>
#include <QWindow>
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
#include <QKeyEvent>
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
#include <iostream>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
#include <string>


namespace northstarcpp::editor {
namespace fs=std::filesystem;
using namespace window_detail;
bool QtEditorWindow::runPawnSwitchGuiSmoke(QString const& root) {
    try {
        QDir dir(root);
        if(!dir.mkpath("assets/models"))
            throw std::runtime_error("Cannot create Pawn GUI QA project");
        QFile source(dir.filePath("assets/models/pawn-switch-smoke.obj"));
        if(!source.open(QIODevice::WriteOnly|QIODevice::Truncate))
            throw std::runtime_error("Cannot create Pawn GUI QA mesh");
        source.write("v -0.2 0 -0.2\nv 0.2 0 -0.2\n"
                     "v 0 1.8 0\nf 1 2 3\n");
        source.close();
        if(!saveScene(dir.filePath("pawn-switch.nscn")))
            throw std::runtime_error("Cannot create Pawn GUI QA scene");
        Scene authored=scene_;
        editor_tools::promote_to_v3(authored);
        auto first=player_blueprint::create(authored,"TestPawnA",
            {0.f,0.f,0.f},"models/pawn-switch-smoke.obj",false);
        auto second=player_blueprint::create(authored,"TestPawnB",
            {4.f,0.f,0.f},"models/pawn-switch-smoke.obj",false);
        scene_pawn::set_startup_pawn(authored,first.pawn,true);
        editScene([&](Scene& scene){scene=std::move(authored);});
        auto selected=[this](std::uint64_t id) {
            for(std::size_t i=0;i<scene_.objects.size();++i)
                if(scene_.objects[i].node.id==id) {
                    chooseObject(static_cast<int>(i));
                    return;
                }
            throw std::runtime_error("Pawn GUI test lost authored entity");
        };
        auto switchViaDialog=[&](std::uint64_t id,bool desired) {
            selected(id);
            bool visible=false,initial=false,accepted=false;
            QTimer::singleShot(0,this,[&] {
                auto* dialog=qobject_cast<QDialog*>(
                    QApplication::activeModalWidget());
                if(!dialog || dialog->objectName()!="playerBlueprintEditor")
                    return;
                auto* local=dialog->findChild<QCheckBox*>(
                    "playerControllerAutoPossess");
                auto* buttons=dialog->findChild<QDialogButtonBox*>(
                    "playerBlueprintButtons");
                if(!local || !buttons)return;
                visible=true;
                initial=local->isChecked();
                local->setChecked(desired);
                auto* save=buttons->button(QDialogButtonBox::Save);
                if(save) {
                    accepted=true;
                    save->click();
                }
                // Never hang a smoke run if model validation rejects Save.
                if(dialog->isVisible())dialog->reject();
            });
            editSelectedPlayerBlueprint(); // Real QDialog, not scene mutation
            if(!visible || !accepted ||
               initial==desired ||
               scene_pawn::is_local(scene_,id)!=desired)
                throw std::runtime_error("Player Blueprint auto-possess GUI did not commit");
        };
        if(scene_pawn::startup_pawn(scene_).id!=first.pawn)
            throw std::runtime_error("Initial Player Blueprint selection invalid");
        gameplay::PlayerController controller;
        if(!controller.auto_possess(scene_) ||
           controller.controlled_entity()!=first.pawn)
            throw std::runtime_error("Runtime failed initial Pawn auto-possess");
        auto const baseline=serialize_scene_v3(scene_);
        switchViaDialog(second.pawn,true);
        if(scene_pawn::startup_pawn(scene_).id!=second.pawn)
            throw std::runtime_error("GUI Pawn switch did not deactivate old Pawn");
        controller.reconcile(scene_);
        if(!controller.auto_possess(scene_) ||
           controller.controlled_entity()!=second.pawn)
            throw std::runtime_error("Runtime controller failed GUI Pawn handoff");
        // Validate the same two-Pawn document in the actual standalone Player,
        // not only the Editor-side PlayerController reference model.
        if(!saveScene())
            throw std::runtime_error("Cannot persist switched two-Pawn QA scene");
        auto const player=playerExecutable();
        if(player.isEmpty())
            throw std::runtime_error("Standalone Player unavailable for Pawn QA");
        QProcess check;
        check.setProgram(player);
        check.setArguments({"--runtime-init-smoke","--scene",
                            dir.filePath("pawn-switch.nscn")});
        check.setWorkingDirectory(QFileInfo(player).absolutePath());
        check.start(QIODevice::ReadOnly);
        if(!check.waitForStarted(8000) || !check.waitForFinished(30000) ||
           check.exitStatus()!=QProcess::NormalExit || check.exitCode()!=0)
            throw std::runtime_error("Standalone two-Pawn runtime init failed: "+
                check.readAllStandardError().right(600).toStdString());
        auto const changed=serialize_scene_v3(scene_);
        if(!undoAction_ || !undoAction_->isEnabled())
            throw std::runtime_error("Ctrl+Z QAction unavailable");
        undoAction_->trigger();
        if(serialize_scene_v3(scene_)!=baseline ||
           scene_pawn::startup_pawn(scene_).id!=first.pawn)
            throw std::runtime_error("GUI Pawn switch Undo lost auto-possess");
        if(!redoAction_ || !redoAction_->isEnabled())
            throw std::runtime_error("Ctrl+Y QAction unavailable");
        redoAction_->trigger();
        if(serialize_scene_v3(scene_)!=changed ||
           scene_pawn::startup_pawn(scene_).id!=second.pawn)
            throw std::runtime_error("GUI Pawn switch Redo lost auto-possess");
        switchViaDialog(first.pawn,true);
        if(scene_pawn::startup_pawn(scene_).id!=first.pawn)
            throw std::runtime_error("Reverse GUI Pawn switch failed");
        if(!undoAction_ || !undoAction_->isEnabled())
            throw std::runtime_error("Ctrl+Z QAction unavailable");
        undoAction_->trigger();
        if(scene_pawn::startup_pawn(scene_).id!=second.pawn)
            throw std::runtime_error("Reverse GUI Pawn Undo failed");
        if(!redoAction_ || !redoAction_->isEnabled())
            throw std::runtime_error("Ctrl+Y QAction unavailable");
        redoAction_->trigger();
        if(scene_pawn::startup_pawn(scene_).id!=first.pawn)
            throw std::runtime_error("Reverse GUI Pawn Redo failed");
        // QA must leave its file untouched; edits are in-memory only.
        return true;
    } catch(std::exception const& error) {
        northstarcpp::diagnostics::console::logf(
            "[ERROR] [Pawn GUI smoke] %s\\n",error.what());
        log("smoke: Pawn GUI switching: "+QString::fromUtf8(error.what()));
        return false;
    }
}
bool QtEditorWindow::runPlaceActorsSmoke() {
    try {
        if(!placeActors_ || !placeActorsDock_ ||
           !placeActors_->hasEntry("camera.free") ||
           !placeActors_->hasEntry("light.point") ||
           !placeActors_->hasEntry("light.spot") ||
           !placeActors_->hasEntry("geometry.torus"))
            throw std::runtime_error("Place Actors dock/registration missing");
        auto* search=placeActors_->findChild<QLineEdit*>("placeActorsSearch");
        auto* list=placeActors_->findChild<QListWidget*>("placeActorsList");
        auto* category=placeActors_->findChild<QComboBox*>("placeActorsCategory");
        if(!search || !list || !category)
            throw std::runtime_error("Place Actors search/list/category missing");
        search->setText("spot");
        if(list->count()!=1 ||
           list->item(0)->data(Qt::UserRole).toString()!="light.spot")
            throw std::runtime_error("Place Actors search did not filter");
        search->clear();

        editor_tools::promote_to_v3(scene_);
        auto const baseline=scene_.objects.size();
        placeActorById("camera.free",{2.f,0.f,3.f});
        if(scene_.objects.size()!=baseline+1)
            throw std::runtime_error("Camera actor was not created");
        auto const cameraId=scene_.objects.back().node.id;
        if(!scene_component_schema(scene_camera::type) ||
           !scene_camera::decode(scene_.components.back().payload))
            throw std::runtime_error("Camera component payload/schema missing");
        editScene([cameraId](Scene& scene) {
            for(auto& component:scene.components)
                if(component.entity_id==cameraId &&
                   component.type==scene_camera::type) {
                    scene_camera::Settings config;
                    config.active=1;config.priority=20;
                    component.payload=scene_camera::encode(config);
                    return;
                }
            throw std::runtime_error("Camera component record not found");
        });
        auto shot=scene_camera::active_shot(scene_);
        if(!shot || shot->priority!=20 ||
           std::abs(shot->pose.position.x-2.f)>.001f)
            throw std::runtime_error("Scene Camera Actor bridge invalid");
        CameraDirector director;
        CameraTarget target;target.eye={0.f,1.6f,0.f};
        director.update(1.f/60.f,target,&scene_);
        if(director.active_shot()!=shot->source)
            throw std::runtime_error("CameraDirector ignored Camera Actor");

        placeActorById("light.point",{1.f,0.f,2.f});
        placeActorById("light.spot",{4.f,0.f,5.f});
        placeActorById("light.directional",{0.f,0.f,0.f});
        placeActorById("light.sky",{0.f,0.f,0.f});
        if(!scene_component_schema("engine.render.light"))
            throw std::runtime_error("Light ECS schema missing");
        const auto lights=render::scene_render_lights(scene_);
        if(lights.size()!=4 || lights[0].direction_cone[3]>=0.f ||
           lights[1].direction_cone[3]<0.f ||
           lights[2].direction_cone[3]!=-2.f ||
           lights[3].direction_cone[3]!=-3.f ||
           std::abs(lights[0].position_range[1]-2.5f)>.001f)
            throw std::runtime_error("Four-kind GPU light bridge invalid: count="+
                std::to_string(lights.size())+" components="+
                std::to_string(scene_.components.size())+
                (lights.size()>0?" pointCone="+
                    std::to_string(lights[0].direction_cone[3])+" pointY="+
                    std::to_string(lights[0].position_range[1]):"")+
                (lights.size()>1?" spotCone="+
                    std::to_string(lights[1].direction_cone[3]):"")+
                (lights.size()>2?" dirCone="+
                    std::to_string(lights[2].direction_cone[3]):"")+
                (lights.size()>3?" skyCone="+
                    std::to_string(lights[3].direction_cone[3]):""));
        if(!placeActors_->hasEntry("light.directional") ||
           !placeActors_->hasEntry("light.sky"))
            throw std::runtime_error("Missing directional/sky Place Actors entries");
        if(!lightSettings_ || !lightType_ || !lightApply_ ||
           lightType_->currentIndex()!=3 || lightSettings_->isHidden())
            throw std::runtime_error("Sky Light details inspector unavailable");
        lightIntensity_->setValue(.5);
        lightApply_->click();
        auto updated=render::scene_render_lights(scene_);
        if(updated.size()!=4 ||
           std::abs(updated[3].color_intensity[3]-.5f)>1e-4f)
            throw std::runtime_error("Light property editing did not reach GPU scene");
        undo();
        updated=render::scene_render_lights(scene_);
        if(updated.size()!=4 ||
           std::abs(updated[3].color_intensity[3]-.30f)>1e-4f)
            throw std::runtime_error("Light edits are not undoable");
        auto searchOutliner=[this](QString const& filter,QString const& expected) {
            outlinerSearch_->setText(filter);
            bool found=false;
            for(QTreeWidgetItemIterator it(outliner_);*it;++it)
                if((*it)->text(0)==expected)found=true;
            outlinerSearch_->clear();
            return found;
        };
        if(!searchOutliner("type:camera","CameraActor") ||
           !searchOutliner("type:light","PointLight"))
            throw std::runtime_error("Camera/Light Outliner filtering missing");
        if(!placeActors_->recentIds().contains("light.spot") ||
           !placeActors_->recentIds().contains("camera.free"))
            throw std::runtime_error("Recent actor placement not recorded");
        bool const previouslyFavorite=
            placeActors_->favoriteIds().contains("light.spot");
        placeActors_->setFavorite("light.spot",!previouslyFavorite);
        QtPlaceActorsPanel reloaded;
        if(reloaded.favoriteIds().contains("light.spot")==previouslyFavorite)
            throw std::runtime_error("Favorites not persisted in QSettings");
        placeActors_->setFavorite("light.spot",previouslyFavorite);
        // New panels also load the persisted recent-actors history.
        if(!reloaded.recentIds().contains("light.spot"))
            throw std::runtime_error("Recent actors not persisted");

        // Provider-supplied ECS schemas are discoverable without modifying
        // the editor's built-in catalog or producing fake Actor proxies.
        auto const pluginType=std::string("com.northstar.qa.placeable");
        auto const pluginValidate=[](void*,std::uint32_t version,void const*,
                                      std::size_t length)->bool {
            return version==1 && length==0;
        };
        if(!register_scene_component_type({pluginType,1,1,pluginValidate,nullptr}))
            throw std::runtime_error("Plugin schema registration failed");
        placeActors_->refreshCatalog();
        auto const pluginId=QString("component.")+QString::fromStdString(pluginType);
        if(!placeActors_->hasEntry(pluginId))
            throw std::runtime_error("Plugin actor not discovered");
        auto const beforePlugin=scene_.objects.size();
        placeActorById(pluginId,{5.f,0.f,7.f});
        if(scene_.objects.size()!=beforePlugin+1 ||
           scene_.components.back().type!=pluginType)
            throw std::runtime_error("Plugin component placement failed");
        unregister_scene_component_type(pluginType);
        placeActors_->refreshCatalog();
        if(placeActors_->hasEntry(pluginId))
            throw std::runtime_error("Unregistered plugin retained in catalog");

        QMimeData mime;
        mime.setData("application/x-northstar-placeable-id","geometry.torus");
        QDragEnterEvent enter(QPoint(90,90),Qt::CopyAction,&mime,
                              Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&enter);
        if(!enter.isAccepted())
            throw std::runtime_error("Viewport rejected actor drag");
        auto const count=scene_.objects.size();
        QDropEvent drop(QPointF(90,90),Qt::CopyAction,&mime,
                        Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&drop);
        if(!drop.isAccepted() || scene_.objects.size()!=count+1 ||
           scene_.objects.back().name!="Torus")
            throw std::runtime_error("Drop did not insert Torus actor");
        undo();
        if(scene_.objects.size()!=count)
            throw std::runtime_error("Dropped actor is not undoable");
        return true;
    } catch(std::exception const& e) {
        northstarcpp::diagnostics::console::logf("[ERROR] [Place Actors smoke] %s\n",e.what());
        log("Place Actors smoke: "+QString::fromUtf8(e.what()));
        return false;
    }
}

bool QtEditorWindow::runSmoke(QString const& base) {
    try {
        // QA must not depend on persisted, possibly collapsed dock sizes.
        // A 10-pixel Outliner viewport cannot accept the visibility-eye click.
        if(outlinerDock_) {
            outlinerDock_->show();
            resizeDocks({outlinerDock_},{240},Qt::Vertical);
            QCoreApplication::processEvents();
        }
        refreshProviderInspector();
        auto* console=findChild<QtEditorScriptConsole*>("editorScriptConsole");
        auto* scriptDock=findChild<QDockWidget*>("editorScriptConsoleDock");
        auto* grant=findChild<QCheckBox*>("editorScriptAllowReads");
        auto* runScript=findChild<QPushButton*>("editorScriptRun");
        auto* scriptResults=findChild<QTreeWidget*>("editorScriptResults");
        if(!console || console->workerStarted() || !scriptDock ||
           !grant || grant->isChecked() ||
           !runScript || !runScript->isEnabled() || !scriptResults ||
           !scriptResults->headerItem() ||
           scriptResults->headerItem()->text(2)!="Type") {
            log("smoke: isolated Editor Script Console/permission UI missing");
            return false;
        }
        auto* apiTable=findChild<QTreeWidget*>("publicEngineApiTree");
        if(!apiTable ||
           apiTable->topLevelItemCount()!=static_cast<int>(
               engine_api_registry_->describe(api::ApiContext::editor).size()) ||
           !engine_api_registry_->resolve<IComponentReflection>(
               "engine.editor.reflection.components",api::ApiContext::editor)) {
            log("smoke: public Engine API registry inspector incomplete");
            return false;
        }
        // Details search does not change the values or widget identity of
        // existing Inspector controls; it only changes visible form rows.
        chooseObject(0);
        auto* filter=findChild<QLineEdit*>("detailsPropertySearch");
        auto* transformGroup=findChild<QToolButton*>("detailsCategoryTransform");
        if(!filter || !transformGroup ||
           !findChild<QToolButton*>("detailsCategoryPhysics")) {
            log("smoke: searchable/collapsible Details sections missing");
            return false;
        }
        auto* formContent=findChild<QWidget*>("inspectorFormContent");
        auto* detailsForm=formContent?qobject_cast<QFormLayout*>(formContent->layout()):nullptr;
        if(!detailsForm) {
            log("smoke: Details form no longer accessible");
            return false;
        }
        int massRow=-1,identityRow=-1;
        QFormLayout::ItemRole itemRole;
        detailsForm->getWidgetPosition(mass_,&massRow,&itemRole);
        detailsForm->getWidgetPosition(objectName_,&identityRow,&itemRole);
        if(massRow<0 || identityRow<0)return false;
        filter->setText("Mass");
        if(!detailsForm->isRowVisible(massRow) ||
            detailsForm->isRowVisible(identityRow) ||
            !findChild<QPushButton*>("applyObjectProperties") ||
            findChild<QPushButton*>("applyObjectProperties")->isHidden() ||
            !findChild<QToolButton*>("detailsFavoritesOnly")) {
            log("smoke: Details field search failed to filter label rows");
            return false;
        }
        filter->setText("group:Physics field:Mass");
        if(!detailsForm->isRowVisible(massRow) ||
           detailsForm->isRowVisible(identityRow)) {
            log("smoke: scoped Details group/field search failed");
            return false;
        }
        filter->setText("group:Actor field:Mass");
        auto* searchFeedback=findChild<QLabel*>("detailsSearchFeedback");
        if(detailsForm->isRowVisible(massRow) || !searchFeedback ||
           !searchFeedback->text().contains("No properties match")) {
            log("smoke: Details no-results feedback failed");
            return false;
        }
        filter->clear();
        chooseObject(-1);
        // The real shortcuts registry must reject binding the Play action
        // to an already occupied editor shortcut.
        auto custom=shortcuts::collect(this);
        int playIndex=-1;
        for(int i=0;i<custom.size();++i)
            if(custom[i].id=="playGameAction")playIndex=i;
        if(playIndex<0 ||
           !shortcuts::isConflict(this,custom,playIndex,
               QKeySequence("Ctrl+Shift+P"),nullptr)) {
            log("smoke: keyboard-shortcut collision detection missing");
            return false;
        }
        if(!shortcuts::isConflict(this,custom,playIndex,
           QKeySequence("Ctrl+Shift+P, Ctrl+1"),nullptr)) {
            log("smoke: prefix-ambiguous keyboard shortcut was accepted");
            return false;
        }
        if(!findChild<QAction*>("editKeyboardShortcutsAction")) {
            log("smoke: Keyboard Shortcuts menu entry missing");
            return false;
        }
        // Viewport drag overlay must be transient; hovering must never
        // instantiate an entity or modify the authored Scene V3.
        QMimeData dragMime;
        dragMime.setData("application/x-northstar-placeable-id","geometry.cube");
        auto countBeforeDrag=scene_.objects.size();
        QDragEnterEvent enter(QPoint(46,57),Qt::CopyAction,
                             &dragMime,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&enter);
        QDragMoveEvent move(QPoint(48,58),Qt::CopyAction,
                           &dragMime,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&move);
        auto* cue=viewport_->findChild<QLabel*>("viewportDropFeedback");
        auto* ghost=viewport_->findChild<QLabel*>("viewportDropGhost");
        if(!cue || cue->isHidden() || !ghost || ghost->isHidden() ||
           !cue->text().contains("geometry.cube") ||
           scene_.objects.size()!=countBeforeDrag) {
            log("smoke: non-mutating viewport drop feedback failed");
            return false;
        }
        QDragLeaveEvent leave;
        QCoreApplication::sendEvent(viewport_,&leave);
        if(!cue->isHidden() || !ghost->isHidden()) {
            log("smoke: viewport drag cue or ghost not hidden after leave");
            return false;
        }
        QMimeData materialMime;
        materialMime.setData("application/x-northstar-asset-reference",
                             "materials/test.ymat");
        QDragEnterEvent materialEnter(QPoint(48,58),Qt::CopyAction,
                                      &materialMime,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&materialEnter);
        QDragMoveEvent materialMove(QPoint(48,58),Qt::CopyAction,
                                    &materialMime,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&materialMove);
        if(!materialMove.isAccepted() || !ghost->isHidden() ||
           !cue->text().contains("assign material") ||
           scene_.objects.size()!=countBeforeDrag) {
            log(QString("smoke: material drop feedback failed accepted=%1 text=%2 actors=%3 baseline=%4")
                .arg(materialMove.isAccepted()).arg(cue->text())
                .arg(scene_.objects.size()).arg(countBeforeDrag));
            return false;
        }
        QCoreApplication::sendEvent(viewport_,&leave);

        // The editor's UE-inspired UX must route to the existing QAction
        // registry; don't accidentally shadow Play/Save or undo shortcuts.
        auto* findCommand=findChild<QAction*>("editorCommandPaletteAction");
        auto* immersive=findChild<QAction*>("immersiveViewportAction");
        auto* layout=findChild<QAction*>("defaultEditorLayoutAction");
        auto* assetLayout=findChild<QAction*>("assetEditorLayoutAction");
        if(!findCommand || !immersive || !layout || !assetLayout ||
            findCommand->shortcut()!=QKeySequence("Ctrl+Shift+P") ||
            immersive->shortcut()!=QKeySequence(Qt::Key_F11) ||
            !findChild<QToolButton*>("toolbarFindCommand")) {
            log("smoke: command palette / immersive layout commands missing");
            return false;
        }
        {
            QtEditorCommandPalette palette(this);
            auto* filter=palette.findChild<QLineEdit*>("commandPaletteSearch");
            auto* results=palette.findChild<QListWidget*>("commandPaletteResults");
            if(!filter || !results) {
                log("smoke: command palette search/results absent");
                return false;
            }
            filter->setText("Play In Editor");
            if(results->count()==0 ||
               !results->item(0)->text().contains("Play In Editor")) {
                log("smoke: palette did not find the real Play QAction");
                return false;
            }
            filter->setText("definitely-not-a-real-editor-command");
            if(results->count()!=0) {
                log("smoke: nonexistent commands must not appear");
                return false;
            }
        }
        QByteArray const beforeImmersive=saveState(1);
        toggleImmersiveViewport();
        if(!immersiveViewport_ || !immersive->isChecked() ||
           (outlinerDock_ && outlinerDock_->isVisible())) {
            log("smoke: F11 failed to focus viewport");
            return false;
        }
        toggleImmersiveViewport();
        if(immersiveViewport_ || immersive->isChecked() ||
           !immersiveWorkspaceBefore_.isEmpty() ||
           (outlinerDock_ && !outlinerDock_->isVisible())) {
            log("smoke: F11 failed to restore docked workspace");
            return false;
        }
        if(beforeImmersive.isEmpty()) {
            log("smoke: missing original dock layout snapshot");
            return false;
        }
        // Verify clean docking after optional panels have been opened. Keep
        // the prior workspace intact for all following smoke checks.
        if(placeActorsDock_)placeActorsDock_->show();
        if(providerDock_)providerDock_->show();
        applyDefaultEditorLayout();
        QCoreApplication::processEvents();
        const bool cleanLayout=outlinerDock_ && detailsDock_ && contentDock_ &&
            dockWidgetArea(outlinerDock_)==Qt::RightDockWidgetArea &&
            dockWidgetArea(detailsDock_)==Qt::RightDockWidgetArea &&
            dockWidgetArea(contentDock_)==Qt::BottomDockWidgetArea &&
            !outlinerDock_->isHidden() && !detailsDock_->isHidden() &&
            !contentDock_->isHidden() &&
            (!placeActorsDock_ || placeActorsDock_->isHidden()) &&
            (!providerDock_ || providerDock_->isHidden()) &&
            (!dependencyDock_ || dependencyDock_->isHidden());
        if(!restoreState(beforeImmersive,1) || !cleanLayout) {
            log("smoke: default level layout lost core docks or leaked diagnostics");
            return false;
        }
        {
            auto const initial=captureEditorLayout();
            auto settings=editorSettings();
            auto const oldPrevious=settings.value("Workspace/PreviousLayoutState");
            auto* save=findChild<QAction*>("saveNamedEditorLayoutAction");
            auto* load=findChild<QMenu*>("loadEditorLayoutMenu");
            auto* previous=findChild<QAction*>("restorePreviousEditorLayoutAction");
            QString const name="Smoke Assets & Scene";
            QString const tabId="contentDockInstance9";
            if(!save || !load || !previous || !createContentBrowserTab(tabId)) {
                log("smoke: layout menu or extra Content Browser unavailable");return false;
            }
            QTimer::singleShot(0,this,[name] {
                if(auto* dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                    dialog->setTextValue(name);
                    dialog->accept();
                }
            });
            save->trigger();
            auto const snapshot=settings.value("Layouts/"+name).toMap();
            auto* extra=findChild<QDockWidget*>(tabId);
            if(!extra || !snapshot.value("ContentBrowserTabs").toStringList().contains(tabId)) {
                log("smoke: named layout did not save the extra Content Browser");return false;
            }
            extra->close();
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            if(providerDock_)providerDock_->show();
            assetLayout->trigger();
            QCoreApplication::processEvents();
            if(findChild<QDockWidget*>(tabId) ||
               dockWidgetArea(contentDock_)!=Qt::LeftDockWidgetArea ||
               !outlinerDock_->isHidden() || (providerDock_ && !providerDock_->isHidden())) {
                log("smoke: Asset Editing did not restore a clean workspace");return false;
            }
            QMetaObject::invokeMethod(load,"aboutToShow",Qt::DirectConnection);
            QAction* saved=nullptr;
            for(auto* action:load->actions())
                if(action->text()=="Smoke Assets && Scene")saved=action;
            if(!saved) {
                log("smoke: named layout missing from loading menu");return false;
            }
            saved->trigger();
            extra=findChild<QDockWidget*>(tabId);
            if(!extra || !tabifiedDockWidgets(contentDock_).contains(extra) ||
               extra->isHidden() || outlinerDock_->isHidden()) {
                log("smoke: named layout did not recreate and re-dock its browser tab");return false;
            }
            previous->trigger();
            if(findChild<QDockWidget*>(tabId) ||
               dockWidgetArea(contentDock_)!=Qt::LeftDockWidgetArea || !outlinerDock_->isHidden()) {
                log("smoke: Previous Layout did not return to Asset Editing");return false;
            }
            previous->trigger();
            if(!findChild<QDockWidget*>(tabId) || outlinerDock_->isHidden()) {
                log("smoke: Previous Layout did not swap back to the named layout");return false;
            }
            auto const beforeFailure=settings.value("Workspace/PreviousLayoutState");
            QVariantMap const invalid{{"State",QByteArray("invalid state")},
                {"ContentBrowserTabs",QStringList{"contentDockInstance8"}}};
            if(switchEditorLayout(invalid)) {
                log("smoke: corrupt Qt dock state was accepted");return false;
            }
            if(findChild<QDockWidget*>("contentDockInstance8") ||
               !findChild<QDockWidget*>(tabId) || outlinerDock_->isHidden()) {
                log(QString("smoke: invalid layout disturbed the active panels "
                    "(has8=%1 has9=%2 outlinerHidden=%3)")
                    .arg(bool(findChild<QDockWidget*>("contentDockInstance8")))
                    .arg(bool(findChild<QDockWidget*>(tabId)))
                    .arg(outlinerDock_->isHidden()));
                return false;
            }
            if(settings.value("Workspace/PreviousLayoutState")!=beforeFailure) {
                log("smoke: invalid layout overwrote Previous Layout");return false;
            }
            toggleImmersiveViewport();
            auto const immersiveBeforeFailure=immersiveWorkspaceBefore_;
            auto const immersiveLayoutBeforeFailure=captureEditorLayout();
            if(switchEditorLayout(invalid) || !immersiveViewport_ ||
               !immersive->isChecked() ||
               immersiveWorkspaceBefore_!=immersiveBeforeFailure ||
               captureEditorLayout()!=immersiveLayoutBeforeFailure ||
               settings.value("Workspace/PreviousLayoutState")!=beforeFailure ||
               !outlinerDock_->isHidden()) {
                log("smoke: corrupt layout changed immersive mode or its previous layout");
                return false;
            }
            toggleImmersiveViewport();
            if(!restoreEditorLayout(initial.value("State")) || !restoreEditorLayout(initial)) {
                log("smoke: legacy and current layouts failed to restore");return false;
            }
            settings.remove("Layouts/"+name);
            if(oldPrevious.isValid())settings.setValue("Workspace/PreviousLayoutState",oldPrevious);
            else settings.remove("Workspace/PreviousLayoutState");
        }
        if(!findChild<QToolButton*>("viewportOptionsButton") ||
           !findChild<QDoubleSpinBox*>("viewportFlySpeed")) {
            log("smoke: compact viewport options missing");
            return false;
        }

        // The UE-style toolbar must live inside the viewport, not as another
        // main-window toolbar, and all controls must mutate real authoring state.
        auto* viewportOverlay=viewport_->findChild<QWidget*>(
            "viewportOverlayToolbar");
        auto* overflow=viewportOverlay?
            viewportOverlay->findChild<QScrollArea*>("viewportToolbarScroll"):nullptr;
        auto* topView=findChild<QAction*>("viewportViewTypeAction1");
        auto* perspectiveView=findChild<QAction*>("viewportViewTypeAction0");
        auto* unlitMode=findChild<QComboBox*>("viewportDrawMode");
        auto* localSpace=findChild<QAction*>("viewportLocalSpaceAction");
        auto* gridSnap=findChild<QAction*>("viewportGridSnapAction");
        auto* rotateSnap=findChild<QAction*>("viewportRotateSnapAction");
        auto* scaleSnap=findChild<QAction*>("viewportScaleSnapAction");
        auto* cameraFov=findChild<QDoubleSpinBox*>("viewportCameraFov");
        auto* nearClip=findChild<QDoubleSpinBox*>("viewportCameraNearClip");
        if(!viewportOverlay || !overflow || !topView || !perspectiveView ||
           !unlitMode || !localSpace || !gridSnap || !rotateSnap ||
           !scaleSnap || !cameraFov || !nearClip ||
           viewportOverlay->parentWidget()!=viewport_ ||
           viewportOverlay->height()>50) {
            log("smoke: embedded viewport toolbar incomplete");
            return false;
        }
        // Keep every action legible by icon and accessible by name.
        for(char const* name:{
            "viewportProjectionButton","viewportRenderModeButton",
            "viewportShowButton","viewportSelectToolButton",
            "viewportMoveToolButton","viewportRotateToolButton",
            "viewportScaleToolButton","viewportCoordinateSpaceButton",
            "viewportGridSnapActionButton","viewportRotateSnapActionButton",
            "viewportScaleSnapActionButton","viewportSpeedButton",
            "viewportCameraButton","viewportOptionsButton"}) {
            auto* button=findChild<QToolButton*>(name);
            if(!button || button->icon().isNull() || button->toolTip().isEmpty() ||
               button->accessibleName().isEmpty()) {
                log(QString("smoke: missing viewport command: ")+name);
                return false;
            }
        }
        auto* projectionLabel=findChild<QToolButton*>("viewportProjectionButton");
        auto* renderLabel=findChild<QToolButton*>("viewportRenderModeButton");
        auto const originalToolbarSize=viewportOverlay->size();
        viewportOverlay->resize(540,originalToolbarSize.height());
        if(projectionLabel->toolButtonStyle()!=Qt::ToolButtonIconOnly ||
           renderLabel->toolButtonStyle()!=Qt::ToolButtonIconOnly) {
            log("smoke: narrow viewport toolbar did not switch to compact controls");
            return false;
        }
        viewportOverlay->resize(1040,originalToolbarSize.height());
        if(projectionLabel->toolButtonStyle()!=Qt::ToolButtonTextBesideIcon ||
           renderLabel->toolButtonStyle()!=Qt::ToolButtonTextBesideIcon) {
            log("smoke: wide viewport toolbar does not expose mode labels");
            return false;
        }
        viewportOverlay->resize(originalToolbarSize);
        const auto originalPose=viewport_->camera().pose;
        topView->trigger();
        const auto leftRay=viewport_->camera().screen_ray(20.f,100.f,
            float(viewport_->width()),float(viewport_->height()));
        const auto rightRay=viewport_->camera().screen_ray(90.f,100.f,
            float(viewport_->width()),float(viewport_->height()));
        if(viewport_->viewType()!=1 || !viewport_->camera().orthographic ||
           projectionLabel->text()!="Top" ||
           std::abs(leftRay.direction.x-rightRay.direction.x)>1.e-5f ||
           std::abs(leftRay.origin.x-rightRay.origin.x)<.001f) {
            log("smoke: orthographic Top view projection and picking disagree");
            return false;
        }
        perspectiveView->trigger();
        if(viewport_->viewType()!=0 || viewport_->camera().orthographic ||
           std::abs(viewport_->camera().pose.yaw-originalPose.yaw)>.001f) {
            log("smoke: Perspective camera was not restored");
            return false;
        }
        const int originalDraw=unlitMode->currentIndex();
        unlitMode->setCurrentIndex(1);
        if(viewport_->drawMode()!=QtEditorViewport::DrawMode::Unlit ||
           renderLabel->text()!="Unlit") {
            log("smoke: Unlit view does not change viewport renderer");
            return false;
        }
        unlitMode->setCurrentIndex(originalDraw);
        const auto wasLocal=localSpace->isChecked();
        localSpace->setChecked(!wasLocal);
        if(gizmoOptions_.local!=(!wasLocal)) {
            log("smoke: Local/World gizmo state not propagated");
            return false;
        }
        localSpace->setChecked(wasLocal);
        const auto translation=gridSnap->isChecked();
        gridSnap->setChecked(!translation);
        if(gizmoOptions_.translation_snap!=(!translation)) {
            log("smoke: translation snap action not bound");
            return false;
        }
        gridSnap->setChecked(translation);
        const float oldFov=viewport_->camera().pose.fov_y_degrees;
        cameraFov->setValue(58.0);
        if(std::abs(viewport_->camera().pose.fov_y_degrees-58.f)>.001f) {
            log("smoke: FOV control did not reach camera");
            return false;
        }
        cameraFov->setValue(oldFov);

        // PIE transport controls are a single icon strip backed by Qt
        // resources; verify all nine bundled 64x64 RGBA assets, not a
        // filesystem dependency that only works in a developer's cwd.
        auto* pieStrip=findChild<QWidget*>("pieControlGroup");
        const std::array<char const*,6> buttons{{
            "piePlayButton","piePauseButton","pieResumeButton",
            "pieStepButton",
            "pieStopButton","pieEjectButton"}};
        if(!pieStrip || pieStrip->findChildren<QToolButton*>().size()!=6 ||
           !playAction_ || !stopAction_ ||
           playAction_->icon().isNull() || stopAction_->icon().isNull() ||
           !playAction_->isEnabled() || stopAction_->isEnabled()) {
            log("smoke: PIE toolbar is missing, invalid or has wrong idle state");
            return false;
        }
        for(auto const* name:buttons)
            if(!pieStrip->findChild<QToolButton*>(name)) {
                log(QString("smoke: PIE control is missing: %1").arg(name));
                return false;
            }
        for(auto const* name:{"play.png","play_disabled_64.png",
                "pause-active.png","resume-active.png","resume-disabled.png",
                "stop-active.png","stop-disabled.png",
                "eject-active.png","eject-disabled.png"}) {
            auto const icon=QImage(QString(":/northstar/play/%1").arg(name));
            if(icon.size()!=QSize(64,64) || !icon.hasAlphaChannel()) {
                log(QString("smoke: PIE icon missing/invalid: %1").arg(name));
                return false;
            }
        }
        for(auto const* name:{"pauseGameAction","resumeGameAction",
                              "stepGameAction",
                              "ejectGameAction"}) {
            auto* action=findChild<QAction*>(name);
            if(!action || action->isEnabled() || action->icon().isNull()) {
                log(QString("smoke: unsupported PIE command must be disabled: %1")
                    .arg(name));
                return false;
            }
        }
        // Search must filter placement proxies without hiding shared Edit actions.
        auto verifyPlacement=[](QToolButton* button)->bool {
            if(!button || !button->menu())return false;
            auto* menu=button->menu();
            auto* search=menu->findChild<QLineEdit*>("actorPlacementSearch");
            auto* shapes=menu->findChild<QMenu*>("placeActorShapes");
            auto* gameplay=menu->findChild<QMenu*>("placeActorGameplay");
            if(!search || !shapes || !gameplay ||
               shapes->actions().size()<5 || gameplay->actions().size()<2)
                return false;
            search->setText("torus");
            bool found=false;
            for(auto* action:menu->actions())
                found|=action->text()=="Torus" && action->isVisible();
            if(shapes->menuAction()->isVisible() || !found)return false;
            search->setText("no_such_actor_type");
            bool hasResults=false;
            for(auto* action:menu->actions())
                hasResults|=action->text()=="Torus" && action->isVisible();
            search->clear();
            return !hasResults && shapes->menuAction()->isVisible() &&
                   gameplay->menuAction()->isVisible();
        };
        auto* mainPlace=findChild<QToolButton*>("createActorButton");
        auto* outlinerPlace=findChild<QToolButton*>("outlinerAdd");
        auto* playModes=findChild<QToolButton*>("playModeButton");
        if(!verifyPlacement(mainPlace) || !verifyPlacement(outlinerPlace) ||
           !playModes || !playModes->menu() ||
           !playModes->menu()->actions().contains(playAction_) ||
           !playModes->menu()->actions().contains(exploreModeAction_) ||
           !findChild<QToolButton*>("toolbarContentButton")) {
            log("smoke: authoring toolbar / placement palette regression");
            return false;
        }
        // Main menu mirrors the UE-style separation of scene editing,
        // dock windows, asset workflows and play controls.
        auto topMenu=[this](QString title)->QMenu* {
            for(auto* action:menuBar()->actions()) {
                auto* menu=action->menu();
                if(menu && QString(menu->title()).remove('&')==title)
                    return menu;
            }
            return nullptr;
        };
        auto* editMenu=topMenu("Edit");
        auto* windowMenu=topMenu("Window");
        auto* toolsMenu=topMenu("Tools");
        auto* playMenu=topMenu("Play");
        bool containsPlacement=false;
        if(editMenu)for(auto* action:editMenu->actions())
            containsPlacement|=action->text().startsWith("Add ");
        if(!editMenu || !windowMenu || !toolsMenu || !playMenu ||
           containsPlacement || !playMenu->actions().contains(playAction_) ||
           !findChild<QAction*>("showContentBrowserAction") ||
           !findChild<QAction*>("createUiDocumentAction") ||
           kind_from_extension(fs::path("test.nui"))!=AssetKind::ui_document ||
           kind_from_extension(fs::path("locomotion.nagraph.xml"))!=
               AssetKind::animation ||
           findChild<QDockWidget*>("textAssetWorkspaceDock")) {
            log("smoke: editor menus or modal asset workflow regressed");
            return false;
        }
                auto* collisionWire=findChild<QCheckBox*>("viewportCollisionWireframe");
        auto* collisionShape=findChild<QComboBox*>("collisionShape");
        if(!collisionShape || !findChild<QComboBox*>("collisionObjectType") ||
           !findChild<QSpinBox*>("collisionSplitsNum") ||
           !findChild<QPushButton*>("collisionGenerateFromMesh") ||
           collisionShape->count()!=5 ||
           colliderSplits_->maximum()!=16) {
            log("smoke: advanced collision authoring controls unavailable");
            return false;
        }
        if(!collisionWire || !collisionShape || colliderX_==nullptr ||
           !findChild<QAction*>("viewCollisionWireframe")) {
            log("smoke: collision wireframe or collider authoring UI is missing");
            return false;
        }
        collisionWire->setChecked(true);
        if(!viewport_->showCollisions()) {
            log("smoke: collision wireframe did not reach the viewport");
            return false;
        }
        collisionWire->setChecked(false);
        if(!providerDock_ || !providers_ || providers_->topLevelItemCount()<11) {
            log("smoke: Engine Providers panel failed to enumerate ABI services");
            return false;
        }
        // Skeleton authoring must remain exposed in the real Qt editor,
        // not only in the standalone animation library.
        auto* skeletonAction=findChild<QAction*>("inspectSkeletonRigAction");
        if(!skeletonAction || !skeletonAction->isEnabled()) {
            log("smoke: skeleton asset inspector action is missing");
            return false;
        }
        auto sampleRig=parse_skeleton_rig(
            R"({"schema":1,"type":"skeleton","bones":[{"name":"root","parent":-1}]})");
        if(sampleRig.bone_count()!=1 ||
           pack_skinning_palette(sampleRig.skinning_palette({},0.f)).size()!=16) {
            log("smoke: Editor skeleton bind palette validation failed");
            return false;
        }
        QDir dir(base);
        if(!dir.mkpath("assets/Meshes"))return false;
        auto file=dir.filePath("assets/Meshes/smoke.obj");
        QFile object(file);
        if(!object.open(QIODevice::WriteOnly))return false;
        object.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
        object.close();
        auto sceneFile=dir.filePath("main.nscn");
        if(!saveScene(sceneFile) || !openScene(sceneFile)) {
            log("smoke: initial save/open failed");return false;
        }
        int before=objectCount();
        createActor("Meshes/smoke.obj",{2,0,4});
        if(objectCount()!=before+1){log("smoke: createActor count mismatch");return false;}
        if(scene_.objects.back().node.asset!="Meshes/smoke.obj"){log("smoke: wrong asset reference");return false;}
        if(!undoAction_->isEnabled()){log("smoke: undo disabled");return false;}
        undo();
        if(objectCount()!=before){log("smoke: undo count mismatch");return false;}
        redo();
        if(objectCount()!=before+1){log("smoke: createActor count mismatch");return false;}
        if(!saveScene() || !openScene(sceneFile)){log("smoke: roundtrip save/open failed");return false;}
        if(scene_.objects.back().node.asset!="Meshes/smoke.obj"){log("smoke: wrong asset reference");return false;}
        // Game View is a temporary presentation override. It must neither
        // lose mixed Show preferences nor leave invisible transform handles.
        {
            auto* gameView=findChild<QAction*>("viewportGameViewAction");
            auto* realtime=findChild<QAction*>("viewportRealtimeAction");
            auto* move=findChild<QAction*>("viewportMoveAction");
            auto* grid=findChild<QAction*>("viewportShowGridAction");
            auto* gizmos=findChild<QAction*>("viewportShowGizmosAction");
            auto* outline=findChild<QAction*>("viewportShowSelectionAction");
            auto* colliders=findChild<QAction*>("viewportShowCollidersAction");
            if(!gameView || !realtime || !move || !grid || !gizmos ||
               !outline || !colliders ||
               gameView->shortcut()!=QKeySequence(Qt::Key_G) ||
               realtime->shortcut()!=QKeySequence("Ctrl+R") ||
               gameView->shortcutContext()!=Qt::WidgetWithChildrenShortcut ||
               realtime->shortcutContext()!=Qt::WidgetWithChildrenShortcut)
                throw std::runtime_error("Viewport preview actions/shortcut scope missing");
            const auto oldPose=viewport_->camera().pose;
            const int oldSelection=selection_;
            const auto oldSelectedIds=selectedActorIds_;
            std::array<QAction*,4> flags{{grid,gizmos,outline,colliders}};
            std::array<bool,4> oldFlags{};
            for(std::size_t i=0;i<flags.size();++i)oldFlags[i]=flags[i]->isChecked();
            QAction* oldMode=nullptr;
            for(char const* id:{"viewportSelectAction","viewportMoveAction",
                                "viewportRotateAction","viewportScaleAction"})
                if(auto* action=findChild<QAction*>(id);action && action->isChecked())
                    oldMode=action;
            const bool oldRealtime=viewport_->realtime();
            gameView->setChecked(false);
            chooseObject(int(scene_.objects.size()-1));
            move->trigger();
            grid->setChecked(true);
            outline->setChecked(false);
            colliders->setChecked(true);
            viewport_->frameSelected();
            const auto handles=viewport_->gizmoGeometry();
            if(!handles.visible)
                throw std::runtime_error("Game View smoke could not frame transform handles");
            const auto revision=scene_api_revision_;
            gameView->trigger();
            if(!viewport_->gameView() || viewport_->gizmoGeometry().visible ||
               !viewport_->showGrid() || !viewport_->showGizmos() ||
               viewport_->showSelectionOutline() || !viewport_->showCollisions())
                throw std::runtime_error("Game View changed Show preferences or retained hidden handles");
            // A drag where the old handle was must not create a transform edit.
            QPointF const point=handles.tips[0];
            QPointF const global=viewport_->mapToGlobal(point.toPoint());
            QMouseEvent down(QEvent::MouseButtonPress,point,global,
                Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QMouseEvent drag(QEvent::MouseMove,point+QPointF(26,0),global+QPointF(26,0),
                Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
            QMouseEvent up(QEvent::MouseButtonRelease,point+QPointF(26,0),global+QPointF(26,0),
                Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(viewport_,&down);
            QApplication::sendEvent(viewport_,&drag);
            QApplication::sendEvent(viewport_,&up);
            if(scene_api_revision_!=revision)
                throw std::runtime_error("An invisible Game View handle changed the scene");
            colliders->setChecked(false); // A Show edit while hidden survives exit.
            gameView->trigger();
            if(viewport_->gameView() || !viewport_->showGrid() ||
               !viewport_->showGizmos() || viewport_->showSelectionOutline() ||
               viewport_->showCollisions())
                throw std::runtime_error("Leaving Game View did not preserve edited Show preferences");

            realtime->setChecked(true);
            if(!viewport_->realtime())
                throw std::runtime_error("Realtime action did not enable preview updates");
            viewport_->setRealtime(false);
            if(realtime->isChecked())
                throw std::runtime_error("Realtime QAction lost viewport state synchronization");
            const auto oldSearch=outlinerSearch_->text();
            outlinerSearch_->clear();
            outlinerSearch_->setFocus();
            QKeyEvent typeG(QEvent::KeyPress,Qt::Key_G,Qt::NoModifier,"g");
            QApplication::sendEvent(outlinerSearch_,&typeG);
            QKeyEvent ctrlR(QEvent::KeyPress,Qt::Key_R,Qt::ControlModifier);
            QApplication::sendEvent(outlinerSearch_,&ctrlR);
            if(outlinerSearch_->text()!="g" || viewport_->gameView() || viewport_->realtime())
                throw std::runtime_error("Viewport shortcuts intercepted Outliner text input");
            outlinerSearch_->setText(oldSearch);
            if(oldMode)oldMode->trigger();
            for(std::size_t i=0;i<flags.size();++i)flags[i]->setChecked(oldFlags[i]);
            realtime->setChecked(oldRealtime);
            selectedActorIds_=oldSelectedIds;
            chooseObject(oldSelection,true);
            viewport_->setCameraPose(oldPose);
        }
        // UE-inspired Outliner: primary label + a fixed-width visibility eye,
        // no Type column or horizontal scrolling.
        if(!outliner_->isHeaderHidden() || outliner_->columnCount()!=2 ||
           outliner_->header()->sectionSize(1)!=32 ||
           outliner_->horizontalScrollBarPolicy()!=Qt::ScrollBarAlwaysOff ||
           !outlinerSearch_->isClearButtonEnabled() ||
           !outlinerDock_->findChild<QLabel*>("outlinerCount") ||
           !outlinerDock_->findChild<QToolButton*>("outlinerViewOptions") ||
           !outlinerDock_->findChild<QAction*>("outlinerExpand") ||
           !outlinerDock_->findChild<QAction*>("outlinerCollapse") ||
           !outlinerDock_->findChild<QAction*>("outlinerSort") ||
           !outlinerDock_->findChild<QToolButton*>("outlinerAdd")) {
            log("smoke: World Outliner layout regression");return false;
        }
        // Assert the actual NSCN parent relationship is represented as a
        // nested World Outliner branch, including ancestor-aware filtering.
        int const actor=int(scene_.objects.size()-1);
        auto const parentId=scene_.objects.front().node.id;
        editScene([actor,parentId](Scene& scene) {
            scene.objects[std::size_t(actor)].node.parent=parentId;
            scene.objects[std::size_t(actor)].name="HierarchyEditorSmoke";
        },actor);
        auto locate=[this](int index)->QTreeWidgetItem* {
            QTreeWidgetItemIterator it(outliner_);
            while(*it) {
                if((*it)->data(0,Qt::UserRole).toInt()==index)return *it;
                ++it;
            }
            return nullptr;
        };
        auto* child=locate(actor);
        if(!child || !child->parent() ||
           child->parent()->data(0,Qt::UserRole).toInt()!=0) {
            log("smoke: World Outliner lost parent hierarchy");return false;
        }
        outlinerSearch_->setText("HierarchyEditorSmoke");
        child=locate(actor);
        if(!child || !child->parent() ||
           child->parent()->data(0,Qt::UserRole).toInt()!=0) {
            log("smoke: hierarchy search hid the matched actor parent");return false;
        }
        // Search supports combined qualifiers, and selection does not
        // recreate the item (important for inline edits and scroll position).
        outlinerSearch_->setText("type:mesh HierarchyEditorSmoke");
        if(!locate(actor)) {
            log("smoke: Outliner type qualifier rejected a mesh");return false;
        }
        outlinerSearch_->setText("type:player HierarchyEditorSmoke");
        if(locate(actor)) {
            log("smoke: Outliner type qualifier returned non-player");return false;
        }
        outlinerSearch_->setText("\"HierarchyEditorSmoke\" -type:light");
        auto* actorCount=outlinerDock_->findChild<QLabel*>("outlinerCount");
        if(!locate(actor) || !locate(0) ||
           !actorCount->text().startsWith("1 of ")) {
            log("smoke: Outliner counted a contextual ancestor as a match");return false;
        }
        outlinerSearch_->setText("name:\"HierarchyEditorSmoke\" asset:\"Meshes/smoke.obj\"");
        if(!locate(actor)) {
            log("smoke: quoted Outliner field search failed");return false;
        }
        outlinerSearch_->setText(QString("id:%1").arg(scene_.objects[std::size_t(actor)].node.id));
        if(!locate(actor)) {
            log("smoke: exact Outliner ID search failed");return false;
        }
        outlinerSearch_->setText("name:HierarchyEditorSmoke -asset:smoke.obj");
        if(locate(actor)) {
            log("smoke: Outliner field exclusion failed");return false;
        }
        outlinerSearch_->setText("HierarchyEditorSmoke -type:mesh");
        if(locate(actor)) {
            log("smoke: Outliner exclusion failed");return false;
        }
        {
            auto settings=editorSettings();
            auto const previous=settings.value("Outliner/SavedSearches");
            settings.setValue("Outliner/SavedSearches",QVariantMap{
                {"Smoke Filter","type:mesh HierarchyEditorSmoke"}});
            auto* saved=outlinerDock_->findChild<QMenu*>("outlinerSavedSearches");
            if(saved)QMetaObject::invokeMethod(saved,"aboutToShow",Qt::DirectConnection);
            auto* preset=saved && !saved->actions().isEmpty()?saved->actions().front():nullptr;
            if(preset)preset->trigger();
            if(previous.isValid())settings.setValue("Outliner/SavedSearches",previous);
            else settings.remove("Outliner/SavedSearches");
            if(!preset || outlinerSearch_->text()!="type:mesh HierarchyEditorSmoke" ||
               !locate(actor)) {
                log("smoke: saved Outliner search did not restore its query");
                return false;
            }
        }
        outlinerSearch_->clear();
        auto* locateSelection=findChild<QToolButton*>("outlinerLocateSelection");
        auto* followViewport=findChild<QAction*>("outlinerFollowViewportSelection");
        auto selectInViewport=[this](int index) {
            QMetaObject::invokeMethod(viewport_,"selectionChanged",Qt::DirectConnection,
                                      Q_ARG(int,index));
        };
        outlinerSearch_->setText("type:player HierarchyEditorSmoke");
        selectInViewport(actor);
        if(!locateSelection || !followViewport || locate(actor) ||
           selection_!=actor || outlinerSearch_->text()!="type:player HierarchyEditorSmoke" ||
           locateSelection->text()!="Reveal" || locateSelection->isHidden()) {
            log("smoke: viewport selection lost the active Outliner search");return false;
        }
        locateSelection->click();
        if(!outlinerSearch_->text().isEmpty() || !locate(actor) ||
           !locate(actor)->isSelected() || locateSelection->text()!="Locate") {
            log("smoke: explicit Outliner reveal failed");return false;
        }
        followViewport->setChecked(false);
        locate(actor)->parent()->setExpanded(false);
        selectInViewport(actor);
        if(locate(actor)->parent()->isExpanded()) {
            log("smoke: disabled Outliner follow expanded a branch");return false;
        }
        followViewport->setChecked(true);
        selectInViewport(actor);
        if(!locate(actor)->parent()->isExpanded()) {
            log("smoke: Outliner follow did not reveal a collapsed branch");return false;
        }
        auto* stable=locate(actor);
        chooseObject(0);
        chooseObject(actor);
        if(locate(actor)!=stable) {
            log("smoke: selection rebuilt the Outliner unexpectedly");return false;
        }
        // Transform-only edits keep QTreeWidgetItem identity/expansion intact.
        editScene([actor](Scene& scene) {
            scene.objects[std::size_t(actor)].position.y+=1.f;
        },actor);
        if(locate(actor)!=stable) {
            log("smoke: transform-only edit rebuilt the Outliner");return false;
        }
        editScene([actor](Scene& scene) {
            scene.objects[std::size_t(actor)].node.parent=0;
        },actor);
        if(locate(actor)!=stable || !stable->parent() ||
           stable->parent()->data(0,Qt::UserRole).toInt()!=-1) {
            log("smoke: hierarchy reparent destroyed an existing Outliner row");
            return false;
        }
        // Restore the authored hierarchy before later NEF8 roundtrip checks.
        editScene([actor,parentId](Scene& scene) {
            scene.objects[std::size_t(actor)].node.parent=parentId;
        },actor);
        if(locate(actor)!=stable) {
            log("smoke: hierarchy restoration replaced the Outliner row");
            return false;
        }
        if(!stable || stable->icon(1).isNull() ||
           !(stable->flags()&Qt::ItemIsEditable)) {
            log("smoke: eye or inline rename is missing");return false;
        }
        stable->setText(0,"InlineRenameSmoke");
        QApplication::processEvents();
        if(scene_.objects[std::size_t(actor)].name!="InlineRenameSmoke") {
            log("smoke: inline rename failed to save");return false;
        }
        undo();
        if(scene_.objects[std::size_t(actor)].name!="HierarchyEditorSmoke") {
            log("smoke: inline rename is not undoable");return false;
        }
        browser_->revealAsset("Meshes/smoke.obj");
        QElapsedTimer usageReady;
        usageReady.start();
        while(browser_->selectedAsset()!="Meshes/smoke.obj" && usageReady.elapsed()<4500) {
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        auto* selectUsers=browser_->findChild<QAction*>("selectActorsUsingAssetAction");
        if(!selectUsers || browser_->selectedAsset()!="Meshes/smoke.obj") {
            log("smoke: asset usage action has no indexed model");
            return false;
        }
        editScene([](Scene& scene){scene.objects[1].node.asset="Meshes/smoke.obj";},actor);
        outlinerSearch_->setText("type:mesh HierarchyEditorSmoke");
        auto const historyBeforeFind=authoring_cursor_;
        auto const revisionBeforeFind=scene_api_revision_;
        selectUsers->trigger();
        if(selectedActorIds_.size()!=2 || outliner_->selectedItems().size()!=2 ||
           selection_!=actor || !outlinerSearch_->text().isEmpty() ||
           authoring_cursor_!=historyBeforeFind || scene_api_revision_!=revisionBeforeFind) {
            log(QString("smoke: asset usage selection has %1 actors and %2 rows, primary %3, filter %4")
                .arg(selectedActorIds_.size()).arg(outliner_->selectedItems().size())
                .arg(selection_).arg(outlinerSearch_->text()));
            return false;
        }
        undo();
        editScene([actor](Scene& scene) {
            editor_tools::assign_actor_material(scene,0,"Materials/Usage.ymat@First");
            editor_tools::assign_actor_material(scene,std::size_t(actor),
                                                "Materials/Usage.ymat@Second");
        },actor);
        selectActorsUsingAsset("Materials/Usage.ymat@First",false,false);
        if(selectedActorIds_.size()!=1 || selection_!=0) {
            log("smoke: asset usage selection included a different library entry");
            return false;
        }
        selectActorsUsingAsset("Materials/Usage.ymat",false,true);
        if(selectedActorIds_.size()!=2 || outliner_->selectedItems().size()!=2) {
            log("smoke: library asset usage selection missed referenced entries");
            return false;
        }
        undo();
        chooseObject(actor);
        auto* first=locate(0);
        auto* second=locate(actor);
        if(!first || !second ||
           outliner_->selectionMode()!=QAbstractItemView::ExtendedSelection) {
            log("smoke: multi-selection unavailable");return false;
        }
        auto x0=scene_.objects[0].position.x;
        auto x1=scene_.objects[std::size_t(actor)].position.x;
        auto y0=scene_.objects[0].position.y;
        first->setSelected(true);
        second->setSelected(true);
        if(selectedActorIds_.size()!=2) {
            log("smoke: multi-selection lost");return false;
        }
        {
            auto* focus=findChild<QAction*>("viewportFocusAction");
            if(!focus) {
                log("smoke: viewport focus command missing");return false;
            }
            viewport_->setViewType(0);
            auto const cameraBefore=viewport_->camera().pose;
            auto const historyBefore=authoring_cursor_;
            editScene([actor](Scene& scene) {
                scene.objects[0].position={-80.f,1.f,-5.f};
                scene.objects[std::size_t(actor)].position={80.f,4.f,12.f};
            },actor);
            auto inside=[this](std::size_t index) {
                float const width=float(viewport_->width());
                float const height=float(viewport_->height());
                auto const p=viewport_->camera().project(scene_.objects[index].position,width,height);
                return p && p->x>width*.03f && p->x<width*.97f &&
                    p->y>height*.03f && p->y<height*.97f;
            };
            focus->trigger();
            bool const perspectiveFit=inside(0) && inside(std::size_t(actor));
            viewport_->setViewType(1);
            focus->trigger();
            bool const orthoFit=inside(0) && inside(std::size_t(actor));
            viewport_->setViewType(0);
            viewport_->setCameraPose(cameraBefore);
            if(!perspectiveFit || !orthoFit || authoring_cursor_!=historyBefore+1) {
                log("smoke: focus did not frame the full selection in both projections");
                return false;
            }
            undo();
        }
        {
            auto const saved=scene_.objects[std::size_t(actor)].position;
            auto const savedFirst=scene_.objects[0].position;
            auto const historyPosition=authoring_cursor_;
            auto* reset=findChild<QToolButton*>("detailsResetPosition");
            if(!reset || px_->prefix()!="X " || py_->prefix()!="Y " || pz_->prefix()!="Z ") {
                log("smoke: transform axis labels or reset action missing");return false;
            }
            reset->click();
            auto const allZero=[](auto const& position) {
                return position.x==0 && position.y==0 && position.z==0;
            };
            if(authoring_cursor_!=historyPosition+1 ||
               !allZero(scene_.objects[0].position) ||
               !allZero(scene_.objects[std::size_t(actor)].position)) {
                log("smoke: resetting multi-selection position was not atomic");return false;
            }
            undo();
            auto const firstNow=scene_.objects[0].position;
            auto const current=scene_.objects[std::size_t(actor)].position;
            if(current.x!=saved.x || current.y!=saved.y || current.z!=saved.z ||
               firstNow.x!=savedFirst.x || firstNow.y!=savedFirst.y || firstNow.z!=savedFirst.z) {
                log("smoke: undo did not restore both positions");return false;
            }
        }
        // Mixed-value Details: explicitly reapplying the primary actor's
        // unchanged value must still update all other selected actors.
        // No unrelated axis may be modified; Undo is one transaction.
        if(std::abs(x0-x1)>0.0001f) {
            if(!px_->property("mixedValues").toBool() ||
               !px_->suffix().contains('*')) {
                log("smoke: mixed position property is not indicated");
                return false;
            }
            auto* input=px_->findChild<QLineEdit*>();
            if(!input || !QMetaObject::invokeMethod(input,"textEdited",Qt::DirectConnection,
                                                   Q_ARG(QString,input->text()))) {
                log("smoke: cannot simulate explicit edit of mixed property");
                return false;
            }
            QMetaObject::invokeMethod(px_,"editingFinished",Qt::DirectConnection);
            if(std::abs(scene_.objects[0].position.x-x1)>.001f ||
               std::abs(scene_.objects[std::size_t(actor)].position.x-x1)>.001f ||
               scene_.objects[0].position.y!=y0) {
                log("smoke: reapplying unchanged primary value skipped mixed actor");
                return false;
            }
            undo();
            if(scene_.objects[0].position.x!=x0 ||
               scene_.objects[std::size_t(actor)].position.x!=x1) {
                log("smoke: mixed-value batch Undo is not atomic");
                return false;
            }
        }
        // Tri-state visibility is a real mixed value, not an unchecked
        // primary actor. Clicking changes only visibility on all selections.
        auto const initialVisible0=scene_.objects[0].node.visible;
        auto const initialVisible1=scene_.objects[std::size_t(actor)].node.visible;
        bool createdVisibleMix=initialVisible0==initialVisible1;
        if(createdVisibleMix)editScene([actor](Scene& next) {
            next.objects[std::size_t(actor)].node.visible=
                !next.objects[0].node.visible;
        });
        if(visible_->checkState()!=Qt::PartiallyChecked) {
            log("smoke: mixed visibility was not shown as tri-state");
            return false;
        }
        visible_->click();
        if(scene_.objects[0].node.visible!=scene_.objects[std::size_t(actor)].node.visible ||
           scene_.objects[0].position.y!=y0) {
            log("smoke: mixed visibility batch click changed unrelated values");
            return false;
        }
        undo();
        if(scene_.objects[0].node.visible==scene_.objects[std::size_t(actor)].node.visible) {
            log("smoke: mixed visibility transaction failed to undo");
            return false;
        }
        if(createdVisibleMix)undo();
        if(scene_.objects[0].node.visible!=initialVisible0 ||
           scene_.objects[std::size_t(actor)].node.visible!=initialVisible1) {
            log("smoke: mixed visibility setup failed to restore originals");
            return false;
        }
        auto const batchX=x1+3.f;
        px_->setValue(batchX);
        QMetaObject::invokeMethod(px_,"editingFinished",Qt::DirectConnection);
        if(std::abs(scene_.objects[0].position.x-batchX)>.001f ||
           std::abs(scene_.objects[std::size_t(actor)].position.x-batchX)>.001f ||
           scene_.objects[0].position.y!=y0) {
            log(QString("smoke: batch transform failed: x0=%1 x1=%2 expected=%3 y0=%4 actualY0=%5 selection=%6 dirty=%7")
                .arg(scene_.objects[0].position.x)
                .arg(scene_.objects[std::size_t(actor)].position.x)
                .arg(batchX).arg(y0).arg(scene_.objects[0].position.y)
                .arg(selectedActorIds_.size()).arg(inspectorDirtyScalars_.size()));
            return false;
        }
        undo();
        if(scene_.objects[0].position.x!=x0 ||
           scene_.objects[std::size_t(actor)].position.x!=x1) {
            log("smoke: batch undo not atomic");return false;
        }

        // Ctrl+D duplicates the complete extended selection in one
        // editor transaction and the next Ctrl+Z undoes both objects.
        auto const batchOriginalCount=scene_.objects.size();
        duplicateSelected();
        if(scene_.objects.size()!=batchOriginalCount+2) {
            log("smoke: batch duplicate should append two actors");
            return false;
        }
        undo();
        if(scene_.objects.size()!=batchOriginalCount) {
            log("smoke: batch duplicate Undo was not atomic");
            return false;
        }
        // Undo may restore primary selection only; explicitly select both
        // IDs to test the semantic batch delete path.
        selectedActorIds_={
            scene_.objects[0].node.id,
            scene_.objects[std::size_t(actor)].node.id
        };
        selection_=0;
        updateOutliner();updateInspector();
        auto const deleting=selectedActorIds_;
        deleteSelected();
        // Removing a selected parent also cascades to all descendants,
        // including selected children: exact removed count need not be 2.
        bool remains=false;
        for(auto const& obj:scene_.objects)
            remains|=deleting.count(obj.node.id)!=0;
        if(remains || scene_.objects.size()>=batchOriginalCount) {
            log("smoke: batch delete failed to remove selected subtrees");
            return false;
        }
        undo();
        if(scene_.objects.size()!=batchOriginalCount) {
            log("smoke: batch delete Undo was not atomic");
            return false;
        }
        chooseObject(0);
        outliner_->expandAll();
        auto* eyeItem=locate(actor);
        if(!eyeItem) {
            log("smoke: target actor disappeared before eye click");return false;
        }
        outliner_->scrollToItem(eyeItem);
        auto const eyeRect=outliner_->visualItemRect(eyeItem);
        QPoint eyePoint(outliner_->header()->sectionViewportPosition(1)+16,
                        eyeRect.center().y());
        if(eyeRect.isEmpty() || !outliner_->viewport()->rect().contains(eyePoint)) {
            log(QString("smoke: visibility eye is outside the tree viewport "
                "rect=(%1,%2,%3,%4) viewport=(%5,%6) eye=(%7,%8) header1=%9")
                .arg(eyeRect.x()).arg(eyeRect.y())
                .arg(eyeRect.width()).arg(eyeRect.height())
                .arg(outliner_->viewport()->width())
                .arg(outliner_->viewport()->height())
                .arg(eyePoint.x()).arg(eyePoint.y())
                .arg(outliner_->header()->sectionViewportPosition(1)));
            return false;
        }
        auto const oldVisibility=scene_.objects[std::size_t(actor)].node.visible;
        QMouseEvent eyeDown(QEvent::MouseButtonPress,
                            QPointF(eyePoint),QPointF(eyePoint),
                            QPointF(outliner_->viewport()->mapToGlobal(eyePoint)),
                            Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(outliner_->viewport(),&eyeDown);
        QApplication::processEvents();
        if(scene_.objects[std::size_t(actor)].node.visible==oldVisibility ||
           selection_!=0) {
            log("smoke: visibility eye did not toggle without selection");return false;
        }
        outlinerSearch_->setText("is:hidden HierarchyEditorSmoke");
        if(oldVisibility && !locate(actor)) {
            log("smoke: hidden actor filter failed");return false;
        }
        outlinerSearch_->clear();
        undo();
        if(scene_.objects[std::size_t(actor)].node.visible!=oldVisibility) {
            log("smoke: visibility toggle could not be undone");return false;
        }
        // Verify cumulative snap: two 1.2m pointer moves should reach
        // 2.0m when 1m snapping is explicitly enabled. The normal UI
        // defaults to smooth unsnapped authoring.
        auto const original=scene_.objects[std::size_t(actor)].position.x;
        chooseObject(actor);
        auto const previousSnap=gizmoOptions_.snap;
        gizmoOptions_.snap=true;
        viewport_->gizmoDragStarted();
        viewport_->gizmoDelta(0,0,1.2f);
        viewport_->gizmoDelta(0,0,1.2f);
        viewport_->gizmoDragFinished();
        gizmoOptions_.snap=previousSnap;
        if(std::abs(scene_.objects[std::size_t(actor)].position.x-original-2.f)>.001f) {
            log("smoke: gizmo drag did not move actor");return false;
        }
        undo();
        if(std::abs(scene_.objects[std::size_t(actor)].position.x-original)>.001f){
            log("smoke: grouped gizmo Undo failed");return false;
        }
        redo();
        if(std::abs(scene_.objects[std::size_t(actor)].position.x-original-2.f)>.001f){
            log("smoke: grouped gizmo Redo failed");return false;
        }
        // Vehicle authoring is a typed facade over the same atomic commands:
        // its mass/collision edits must be undoable and version-conflict safe.
        {
            auto vehicleApi=engine_api_registry_->resolve<IEditorVehiclesApi>(
                "engine.editor.vehicles",api::ApiContext::editor);
            auto commandApi=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!vehicleApi || !commandApi)
                throw std::runtime_error("Editor Vehicles provider missing");
            auto const actorId=scene_.objects[std::size_t(actor)].node.id;
            auto const saved=vehicleApi->describe(actorId);
            auto const version=commandApi->revision();
            auto const nextMass=saved.mass_kg+200.f;
            auto const receipt=vehicleApi->setPhysics(
                actorId,nextMass,!saved.collision,version);
            auto const changed=vehicleApi->describe(actorId);
            if(!receipt.changed || changed.mass_kg!=nextMass ||
               changed.collision==saved.collision ||
               commandApi->revision()!=version+1)
                throw std::runtime_error("Vehicle API physics write failed");
            bool stale=false;
            try {vehicleApi->setPhysics(actorId,1.f,false,version);}
            catch(std::runtime_error const&){stale=true;}
            if(!stale)
                throw std::runtime_error("Vehicle API stale revision allowed");
            undo();
            auto restored=vehicleApi->describe(actorId);
            if(restored.mass_kg!=saved.mass_kg ||
               restored.collision!=saved.collision)
                throw std::runtime_error("Vehicle physics Undo failed");
        }
        // Discriminate save/reload failure from a true parent ID codec error.
        if(!saveScene()) {
            log("smoke: hierarchy roundtrip saveScene() failed");return false;
        }
        if(!openScene(sceneFile)) {
            log("smoke: hierarchy roundtrip openScene() failed: "+sceneFile);
            return false;
        }
        if(std::size_t(actor)>=scene_.objects.size()) {
            log(QString("smoke: hierarchy roundtrip missing actor index %1 count=%2")
                .arg(actor).arg(scene_.objects.size()));return false;
        }
        auto const actualParent=scene_.objects[std::size_t(actor)].node.parent;
        if(actualParent!=parentId) {
            log(QString("smoke: NEF8 parent mismatch expected=%1 actual=%2 actor=%3")
                .arg(qulonglong(parentId)).arg(qulonglong(actualParent))
                .arg(actor));return false;
        }
        // Project manifest must select FPS mode without a manually configured flag.
        QFile manifest(dir.filePath("northstarcpp.project.json"));
        if(!manifest.open(QIODevice::WriteOnly | QIODevice::Truncate))return false;
        manifest.write("{\"engine\":\"NorthStarCpp\",\"game_mode\":\"fps\"}");
        manifest.close();
        if(!openScene(sceneFile) || !fpsModeAction_->isChecked() ||
           exploreModeAction_->isChecked()){
            log("smoke: project FPS launch mode detection failed");return false;
        }
        // Drag/drop targets must be real registered layers in the NSCN.
        editScene([](Scene& scene) {
            scene.layers.push_back(SceneLayer{"EditorSmokeLayer",true});
        },actor);
        // Exercise the same actor drop callback used by the Outliner drag/drop.
        auto* tree=static_cast<ActorTreeWidget*>(outliner_);
        tree->moveActor(actor,-1,"EditorSmokeLayer");
        if(scene_.objects[std::size_t(actor)].node.parent!=0 ||
           scene_.objects[std::size_t(actor)].node.layer!="EditorSmokeLayer"){
            log("smoke: actor reparent to layer failed");return false;
        }
        undo();
        if(scene_.objects[std::size_t(actor)].node.parent!=parentId){
            log("smoke: hierarchy Undo failed");return false;
        }
        redo();
        if(scene_.objects[std::size_t(actor)].node.layer!="EditorSmokeLayer"){
            log("smoke: hierarchy Redo failed");return false;
        }
        // Multi-selection drops commit once, preserve selected subtrees, and
        // reject edits made while the nested drag event loop was running.
        {
            auto const selectionBefore=selection_;
            auto const selectedBefore=selectedActorIds_;
            std::uint64_t firstId=1;
            for(auto const& object:scene_.objects)
                firstId=std::max(firstId,object.node.id+1);
            editScene([firstId](Scene& scene) {
                for(std::uint64_t offset=0;offset<4;++offset) {
                    SceneObject object;
                    object.name="OutlinerBatchSmoke"+std::to_string(offset);
                    object.node.id=firstId+offset;
                    object.node.parent=offset==1?firstId:0;
                    object.node.layer=offset==3?"EditorSmokeLayer":"Default";
                    scene.objects.push_back(std::move(object));
                }
            });
            auto objectFor=[this](std::uint64_t id)->SceneObject const& {
                auto found=std::find_if(scene_.objects.begin(),scene_.objects.end(),
                    [id](SceneObject const& object) {return object.node.id==id;});
                if(found==scene_.objects.end())
                    throw std::runtime_error("Outliner multi-drag fixture missing");
                return *found;
            };
            selectedActorIds_={firstId,firstId+1,firstId+2};
            selection_=int(scene_.objects.size())-4;
            updateOutliner();
            updateInspector();
            OutlinerReparentRequest request;
            request.expected_revision=scene_api_revision_;
            request.actors={{firstId,-1},{firstId+1,-1},{firstId+2,-1}};
            request.actor_target=true;
            request.target={firstId+3,-1};
            auto const revisionBefore=scene_api_revision_;
            tree->moveActors(request);
            if(scene_api_revision_!=revisionBefore+1 ||
               objectFor(firstId).node.parent!=firstId+3 ||
               objectFor(firstId+2).node.parent!=firstId+3 ||
               objectFor(firstId+1).node.parent!=firstId ||
               objectFor(firstId+1).node.layer!="Default" ||
               selectedActorIds_.size()!=3) {
                log("smoke: multi-actor drop did not preserve one transaction and subtree");
                return false;
            }
            undo();
            if(objectFor(firstId).node.parent!=0 ||
               objectFor(firstId+2).node.parent!=0 ||
               objectFor(firstId).node.layer!="Default" ||
               objectFor(firstId+2).node.layer!="Default" ||
               objectFor(firstId+1).node.parent!=firstId) {
                log("smoke: multi-actor hierarchy Undo was not atomic");
                return false;
            }
            redo();
            if(objectFor(firstId).node.parent!=firstId+3 ||
               objectFor(firstId+2).node.parent!=firstId+3 ||
               objectFor(firstId+1).node.parent!=firstId) {
                log("smoke: multi-actor hierarchy Redo failed");
                return false;
            }
            auto const unchangedRevision=scene_api_revision_;
            tree->moveActors(request); // still carries the pre-drag revision
            request.expected_revision=scene_api_revision_;
            request.target={firstId+1,-1};
            tree->moveActors(request); // target is in one selected subtree
            if(scene_api_revision_!=unchangedRevision ||
               objectFor(firstId).node.parent!=firstId+3 ||
               objectFor(firstId+2).node.parent!=firstId+3) {
                log("smoke: stale or cyclic multi-actor drop modified the scene");
                return false;
            }
            undo(); // one entire hierarchy transaction
            undo(); // remove the isolated drag fixture
            selection_=selectionBefore;
            selectedActorIds_=selectedBefore;
            updateOutliner();
            updateInspector();
        }
        // Camera bookmark actions must store and restore a precise pose.
        auto savedPose=viewport_->camera().pose;
        savedPose.position.x+=45.f;
        viewport_->setCameraPose(savedPose);
        QAction* saveBookmark=nullptr;
        QAction* recallBookmark=nullptr;
        for(auto* action:findChildren<QAction*>()) {
            if(action->text()=="Store Bookmark 1")saveBookmark=action;
            if(action->text()=="Go To Bookmark 1")recallBookmark=action;
        }
        if(!saveBookmark || !recallBookmark){
            log("smoke: camera bookmark actions missing");return false;
        }
        saveBookmark->trigger();
        auto otherPose=savedPose;
        otherPose.position.x+=70.f;
        viewport_->setCameraPose(otherPose);
        recallBookmark->trigger();
        if(std::abs(viewport_->camera().pose.position.x-
                    savedPose.position.x)>.001f) {
            log("smoke: camera bookmark recall failed");return false;
        }
        editorSettings().remove(
            sceneCameraKey(file_)+"/Bookmark1");
        // Typed Editor Commands must preserve unknown payload bytes, apply
        // two scalar writes as one Undo checkpoint, and roll back atomically.
        {
            auto commands=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!commands)throw std::runtime_error("Editor Commands provider missing");
            std::string const type="com.northstar.qa.scalar-fields";
            auto const validate=[](void*,std::uint32_t version,
                                   void const* data,std::size_t size) {
                return version==1 && data && size==12;
            };
            if(!register_scene_component_type({
                type,1,1,validate,nullptr,
                {{"Count",SceneComponentFieldKind::UInt32,0},
                 {"Gain",SceneComponentFieldKind::Float32,4}}}))
                throw std::runtime_error("Typed component schema unavailable");
            auto const id=scene_.objects[std::size_t(actor)].node.id;
            std::string payload(12,'\0');
            auto initialCount=std::uint32_t{3};
            float initialGain=1.f;
            std::memcpy(payload.data(),&initialCount,sizeof(initialCount));
            std::memcpy(payload.data()+4,&initialGain,sizeof(initialGain));
            payload[8]=char(0xa5);payload[9]=char(0x5c);
            editScene([&](Scene& target) {
                target.components.push_back({id,type,1,payload});
            },actor);
            auto const before=commands->revision();
            EditorCommand updateCount;
            updateCount.kind=EditorCommandKind::set_component_field;
            updateCount.entity_id=id;updateCount.component_type=type;
            updateCount.component_version=1;updateCount.field_label="Count";
            updateCount.field_value=std::uint32_t{7};
            EditorCommand updateGain=updateCount;
            updateGain.field_label="Gain";updateGain.field_value=2.5f;
            auto const receipt=commands->execute({{updateCount,updateGain},before});
            auto const& after=scene_.components.back();
            auto count=read_scene_component_field(after,{"Count",
                SceneComponentFieldKind::UInt32,0});
            auto gain=read_scene_component_field(after,{"Gain",
                SceneComponentFieldKind::Float32,4});
            if(!receipt.changed || receipt.operations_applied!=2 ||
               commands->revision()!=before+1 ||
               !count || std::get<std::uint32_t>(*count)!=7 ||
               !gain || std::get<float>(*gain)!=2.5f ||
               after.payload[8]!=char(0xa5) || after.payload[9]!=char(0x5c))
                throw std::runtime_error("Typed component transaction corrupted payload");
            auto const expectedPayload=after.payload;
            auto invalid=updateGain;
            invalid.field_label="UnknownField";
            bool rejected=false;
            try {commands->execute({{updateCount,invalid},commands->revision()});}
            catch(std::invalid_argument const&){rejected=true;}
            if(!rejected || scene_.components.back().payload!=expectedPayload)
                throw std::runtime_error("Invalid field batch was not atomic");
            auto const noOp=commands->execute({{updateCount},commands->revision()});
            if(noOp.changed || noOp.operations_applied ||
               commands->revision()!=before+1)
                throw std::runtime_error("No-op field edit created an Undo");
            undo();
            auto restored=read_scene_component_field(scene_.components.back(),
                {"Count",SceneComponentFieldKind::UInt32,0});
            if(!restored || std::get<std::uint32_t>(*restored)!=3)
                throw std::runtime_error("Typed component Undo failed");
            redo();
            auto again=read_scene_component_field(scene_.components.back(),
                {"Count",SceneComponentFieldKind::UInt32,0});
            if(!again || std::get<std::uint32_t>(*again)!=7)
                throw std::runtime_error("Typed component Redo failed");
            undo();
            // Real V8 tests: no implicit write authority from ordinary
            // scene grants, exact component field allowlist, revocation.
            auto* objectWrite=findChild<QCheckBox*>("editorScriptAllowSceneEdit");
            auto* entityInput=findChild<QLineEdit*>("editorScriptAllowedEntityId");
            auto* fieldGrant=findChild<QCheckBox*>("editorScriptAllowComponentField");
            auto* typeInput=findChild<QLineEdit*>("editorScriptAllowedComponentType");
            auto* fieldInput=findChild<QLineEdit*>("editorScriptAllowedComponentField");
            if(!console || !grant || !objectWrite || !entityInput ||
               !fieldGrant || !typeInput || !fieldInput ||
               fieldGrant->isChecked())
                throw std::runtime_error("Component field Script Console ACL missing");
            auto const runScriptField=[&](QString js) {
                console->executeSource(std::move(js));
                QElapsedTimer timeout;timeout.start();
                while(console->busy() && timeout.elapsed()<6500) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                    QThread::msleep(5);
                }
                if(console->busy())
                    throw std::runtime_error("Component V8 script timed out");
                auto* tree=console->results();
                auto* last=tree && tree->topLevelItemCount()?
                    tree->topLevelItem(tree->topLevelItemCount()-1):nullptr;
                if(!last || last->text(1)!="PASS" || !last->childCount())
                    throw std::runtime_error("Component V8 script failed");
                return last->child(0)->text(1);
            };
            grant->setChecked(true);
            objectWrite->setChecked(true);
            entityInput->setText(QString::number(id));
            typeInput->setText(QString::fromStdString(type));
            fieldInput->setText("Count");
            auto const script=QString(
                "engine.editor.commands.execute([{"
                "type:'componentField',id:'%1',componentType:'%2',"
                "componentVersion:1,field:'Count',valueKind:'uint32',value:9"
                "}],engine.editor.commands.getRevision())").arg(id)
                    .arg(QString::fromStdString(type));
            if(runScriptField(
                "(function(){try{"+script+";return false;}"
                "catch(e){return true}})()")!="true")
                throw std::runtime_error("Component V8 write was allowed without grant");
            // Mod-facing JavaScript reads real typed Reflection data,
            // without a raw payload or a write grant.
            auto const readFields=QString(
                "(function(){const r=engine.editor.commands.getRevision();"
                "const c=engine.editor.scene.getComponentFields('%1','%2',r);"
                "return c && c.version===1 && c.fields.length===2"
                " && c.fields.some(f=>f.name==='Count' && f.value===3)"
                " && c.fields.some(f=>f.name==='Gain' && f.value===1)"
                " && !('payload' in c)})()").arg(id)
                    .arg(QString::fromStdString(type));
            if(runScriptField(readFields)!="true")
                throw std::runtime_error("V8 typed Reflection query failed");
            auto const pages=QString(
                "(function(){const r=engine.editor.commands.getRevision();"
                "const p=engine.editor.scene.listObjectsPage(0,r);"
                "return p.revision===r && p.total>0"
                " && p.objects.some(x=>x.id==='%1')"
                " && p.objects.length<=128})()").arg(id);
            if(runScriptField(pages)!="true")
                throw std::runtime_error("V8 paginated scene query failed");
            fieldGrant->setChecked(true);
            if(runScriptField(script).isEmpty())
                throw std::runtime_error("Allowed V8 component write returned empty result");
            auto scalar=read_scene_component_field(scene_.components.back(),
                {"Count",SceneComponentFieldKind::UInt32,0});
            if(!scalar || std::get<std::uint32_t>(*scalar)!=9)
                throw std::runtime_error("V8 field write failed to reach scene");
            auto const unauthorized=QString(
                "(function(){try{engine.editor.commands.execute([{"
                "type:'componentField',id:'%1',componentType:'%2',"
                "componentVersion:1,field:'Gain',valueKind:'float32',value:8"
                "}],engine.editor.commands.getRevision());return false;}"
                "catch(e){return true}})()").arg(id)
                    .arg(QString::fromStdString(type));
            if(runScriptField(unauthorized)!="true")
                throw std::runtime_error("Script field allowlist bypassed");
            fieldGrant->setChecked(false);
            if(runScriptField(
                "(function(){try{"+script+";return false;}"
                "catch(e){return true}})()")!="true")
                throw std::runtime_error("Revoked component grant remained active");
            undo();
            auto returned=read_scene_component_field(scene_.components.back(),
                {"Count",SceneComponentFieldKind::UInt32,0});
            if(!returned || std::get<std::uint32_t>(*returned)!=3)
                throw std::runtime_error("V8 component Undo failed");
            objectWrite->setChecked(false);
            grant->setChecked(false);
            editScene([&](Scene& target) {
                target.components.erase(std::remove_if(
                    target.components.begin(),target.components.end(),
                    [&](SceneComponentBlob const& c){
                        return c.entity_id==id && c.type==type;
                    }),target.components.end());
            },actor);
            unregister_scene_component_type(type);
        }
        // Create/remove component through the same typed transaction route.
        // An unknown provider's bytes must remain opaque, and the native
        // transaction must retain the ordinary one-step Undo/Redo semantics.
        {
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            auto const actorId=scene_.objects[std::size_t(actor)].node.id;
            SceneComponentBlob blob{actorId,"com.northstar.qa.lifecycle",3,
                std::string{char(0),char(0xFF),char(0xA5)}};
            EditorCommand create;
            create.kind=EditorCommandKind::create_component;
            create.entity_id=actorId;
            create.component_blob=blob;
            auto const countBefore=scene_.components.size();
            auto const created=service->execute({{create},service->revision()});
            if(!created.changed || scene_.components.size()!=countBefore+1 ||
               scene_.components.back().payload!=blob.payload)
                throw std::runtime_error("Component create command failed");
            undo();
            if(scene_.components.size()!=countBefore)
                throw std::runtime_error("Component create Undo failed");
            redo();
            if(scene_.components.size()!=countBefore+1)
                throw std::runtime_error("Component create Redo failed");
            EditorCommand remove;
            remove.kind=EditorCommandKind::remove_component;
            remove.entity_id=actorId;
            remove.component_type=blob.type;
            remove.component_version=blob.version;
            auto const removed=service->execute({{remove},service->revision()});
            if(!removed.changed || scene_.components.size()!=countBefore)
                throw std::runtime_error("Component remove command failed");
            undo();
            if(scene_.components.size()!=countBefore+1 ||
               scene_.components.back().payload!=blob.payload)
                throw std::runtime_error("Component remove Undo lost opaque bytes");
            redo();
            if(scene_.components.size()!=countBefore)
                throw std::runtime_error("Component remove Redo failed");
            bool invalidVersion=false;
            try {service->execute({{remove},service->revision()});}
            catch(std::out_of_range const&){invalidVersion=true;}
            if(!invalidVersion)
                throw std::runtime_error("Missing component removal was accepted");
        }
        // Unknown ECS components must remain byte-for-byte intact across
        // editing, undo/redo and NEF8 ListFile serialization.
        auto const entityId=scene_.objects[std::size_t(actor)].node.id;
        auto const componentsBefore=scene_.components;
        auto const unchangedComponents=[this,&componentsBefore] {
            if(scene_.components.size()!=componentsBefore.size())return false;
            for(std::size_t k=0;k<componentsBefore.size();++k) {
                auto const& left=componentsBefore[k];
                auto const& right=scene_.components[k];
                if(left.entity_id!=right.entity_id || left.type!=right.type ||
                   left.version!=right.version || left.payload!=right.payload)
                    return false;
            }
            return true;
        };
        std::string const opaqueBytes{char(0),char(0xff),char(0xa5),char(0x0a)};
        editScene([entityId,&opaqueBytes](Scene& scene) {
            scene.components.push_back(SceneComponentBlob{
                entityId,"com.kaylasystems.editor.smoke",17,opaqueBytes});
        },actor);
        if(scene_.components.size()!=componentsBefore.size()+1 || !components_ ||
           components_->topLevelItemCount()!=1 ||
           components_->topLevelItem(0)->text(3)!="Opaque / Unavailable") {
            log("smoke: plugin component inspector lost opaque record");return false;
        }
        undo();
        if(!unchangedComponents()) {
            log("smoke: component Undo failed");return false;
        }
        redo();
        if(scene_.components.size()!=componentsBefore.size()+1 ||
           scene_.components.back().payload!=opaqueBytes) {
            log("smoke: component Redo lost binary payload");return false;
        }
        if(!saveScene() || !openScene(sceneFile) ||
           scene_.components.size()!=componentsBefore.size()+1 ||
           scene_.components.back().payload!=opaqueBytes ||
           scene_.components.back().version!=17 ||
           scene_.components.back().entity_id!=entityId) {
            log(QString("smoke: NEF8 opaque ECS component roundtrip failed components=%1 expected=%2 backVersion=%3 backOwner=%4 expectedOwner=%5 bytesEqual=%6 bytes=%7").arg(scene_.components.size()).arg(componentsBefore.size()+1).arg(scene_.components.empty()?0:scene_.components.back().version).arg(scene_.components.empty()?0:scene_.components.back().entity_id).arg(entityId).arg(!scene_.components.empty() && scene_.components.back().payload==opaqueBytes).arg(scene_.components.empty()?0:scene_.components.back().payload.size()));return false;
        }
        // Exercise the actual modal hex editor and its OK validation handler,
        // not a direct scene mutation. Binary 00 and FF must survive Qt.
        chooseObject(actor);
        components_->setCurrentItem(components_->topLevelItem(0));
        bool dialogPopulated=false;
        QTimer::singleShot(0,this,[&dialogPopulated] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* payload=dialog->findChild<QPlainTextEdit*>("componentHexPayload");
            auto* version=dialog->findChild<QLineEdit*>("componentSchemaVersion");
            auto* buttons=dialog->findChild<QDialogButtonBox*>();
            if(!payload || !version || !buttons)return;
            payload->setPlainText("00 ff aa 7e");
            version->setText("18");
            dialogPopulated=true;
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        editComponent(false);
        std::string const changedBytes{char(0),char(0xff),char(0xaa),char(0x7e)};
        if(!dialogPopulated || scene_.components.size()!=componentsBefore.size()+1 ||
           scene_.components.back().payload!=changedBytes ||
           scene_.components.back().version!=18) {
            log("smoke: raw ECS component dialog failed");return false;
        }
        undo();
        if(scene_.components.size()!=componentsBefore.size()+1 ||
           scene_.components.back().payload!=opaqueBytes ||
           scene_.components.back().version!=17) {
            log("smoke: component dialog Undo failed");return false;
        }
        redo();
        if(scene_.components.size()!=componentsBefore.size()+1 ||
           scene_.components.back().payload!=changedBytes ||
           scene_.components.back().version!=18) {
            log("smoke: component dialog Redo failed");return false;
        }
        if(!saveScene() || !openScene(sceneFile) ||
           scene_.components.size()!=componentsBefore.size()+1 ||
           scene_.components.back().payload!=changedBytes ||
           scene_.components.back().version!=18) {
            log("smoke: component dialog NEF8 roundtrip failed");return false;
        }
        // Real Qt authoring path and NSCN serialization contract.
        auto const previousActorCount=scene_.objects.size();
        auto const previousComponentCount=scene_.components.size();
        createProceduralActor("Torus",
            {sizeof(NorthStarGeometryRequest),NORTHSTAR_GEOMETRY_TORUS,0,0,
             .65f,.24f,24,12});
        if(scene_.objects.size()!=previousActorCount+1 ||
           scene_.components.size()!=previousComponentCount+1 ||
           scene_.components.back().type!=geometry_primitive_component ||
           !scene_component_schema(geometry_primitive_component)) {
            log("smoke: geometry authoring or registry failed");return false;
        }
        auto const geometryId=scene_.objects.back().node.id;
        if(scene_.components.back().entity_id!=geometryId ||
           !saveScene() || !openScene(sceneFile) ||
           scene_.components.back().entity_id!=geometryId ||
           scene_.components.back().type!=geometry_primitive_component) {
            log("smoke: geometry NEF8 roundtrip failed");return false;
        }
        // Material is an asset reference, NOT a texture on a scene actor.
        // Exercise the actual Content->Drop->Material->Inspector->Undo/Save path.
        if(!dir.mkpath("assets/Textures"))return false;
        QImage sampleTexture(16,16,QImage::Format_ARGB32);
        sampleTexture.fill(QColor("#cf7b43"));
        if(!sampleTexture.save(dir.filePath("assets/Textures/editor-smoke.png")))
            return false;
        chooseObject(actor);
        handleAssetDrop("Textures/editor-smoke.png",{0,1,0},actor);
        auto const createdMaterial=from8(editor_tools::actor_material(
            scene_,std::size_t(actor)));
        qWarning()<<"material smoke ref"<<createdMaterial
                  <<"picker"<<materialPicker_->currentData().toString()
                  <<"recognition"<<material_authoring::is_material(createdMaterial)
                  <<"catalog"<<int(kind_from_extension(fs::path(utf8(createdMaterial))))
                  <<"components"<<scene_.components.size()
                  <<"file"<<QFileInfo::exists(
                       QDir(folderRoot(file_)).filePath(createdMaterial));
        if(!material_authoring::is_material(createdMaterial) ||
           materialPicker_->currentData().toString()!=createdMaterial ||
           kind_from_extension(fs::path(utf8(createdMaterial)))!=AssetKind::material) {
            log(QString("smoke material failed: reference='%1', picker='%2', recognized=%3, kind=%4, components=%5")
                .arg(createdMaterial,materialPicker_->currentData().toString())
                .arg(material_authoring::is_material(createdMaterial))
                .arg(int(kind_from_extension(fs::path(utf8(createdMaterial)))))
                .arg(scene_.components.size()));
            return false;
        }
        auto const contentRoot=native(folderRoot(file_));
        auto descriptor=material_authoring::load_descriptor(contentRoot,createdMaterial);
        auto const importedTexture=descriptor.value("base_color_texture").toString();
        if(!importedTexture.startsWith("Textures/") ||
           !importedTexture.contains(".ytd@editor-smoke") ||
           !QFileInfo::exists(QDir(folderRoot(file_)).filePath(
               importedTexture.left(importedTexture.indexOf('@')))) ||
           !QFileInfo::exists(QDir(folderRoot(file_)).filePath(createdMaterial))) {
            log("smoke: texture was not bound to material Base Color");return false;
        }
        undo();
        if(!editor_tools::actor_material(scene_,std::size_t(actor)).empty()) {
            log("smoke: material assignment Undo failed");return false;
        }
        redo();
        if(from8(editor_tools::actor_material(scene_,std::size_t(actor)))!=createdMaterial) {
            log("smoke: material assignment Redo failed");return false;
        }
        if(!saveScene() || !openScene(sceneFile) ||
           from8(editor_tools::actor_material(scene_,std::size_t(actor)))!=createdMaterial) {
            log("smoke: material binding was not serialized");return false;
        }
        chooseObject(actor);
        if(materialPicker_->currentData().toString()!=createdMaterial) {
            log("smoke: inspector did not restore selected material");return false;
        }
        // Edit the material descriptor itself without modifying scene actor
        // texture pointers (the actor has none). Read after atomic save.
        bool materialEditorSaved=false;
        QTimer::singleShot(0,this,[&materialEditorSaved] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog || dialog->objectName()!="northstarMaterialEditor")return;
            auto* rough=dialog->findChild<QDoubleSpinBox*>("material_roughness");
            auto* buttons=dialog->findChild<QDialogButtonBox*>();
            if(!rough || !buttons)return;
            rough->setValue(.27);
            materialEditorSaved=true;
            buttons->button(QDialogButtonBox::Save)->click();
        });
        openMaterialEditor(createdMaterial);
        descriptor=material_authoring::load_descriptor(contentRoot,createdMaterial);
        if(!materialEditorSaved ||
           std::abs(descriptor.value("roughness").toDouble()-0.27)>.0001) {
            log("smoke: Material Editor modal save did not persist roughness");return false;
        }
        // Existing material selection uses the same scene component; only
        // texture drops generate a new descriptor.
        auto const anotherMaterial=material_authoring::make_material_for_texture(
            contentRoot,"Textures/editor-smoke.png");
        refreshMaterialChoices(true);
        updateInspector();
        auto const option=materialPicker_->findData(anotherMaterial);
        if(option<1) {
            log("smoke: material picker omitted existing material");return false;
        }
        materialPicker_->setCurrentIndex(option);
        if(from8(editor_tools::actor_material(scene_,std::size_t(actor)))!=anotherMaterial) {
            log("smoke: choosing material did not assign it");return false;
        }
        handleAssetDrop(createdMaterial,{0,1,0},actor);
        if(from8(editor_tools::actor_material(scene_,std::size_t(actor)))!=createdMaterial) {
            log("smoke: dropping existing material failed");return false;
        }
        materialPicker_->setCurrentIndex(0);
        if(!editor_tools::actor_material(scene_,std::size_t(actor)).empty()) {
            log("smoke: None material must clear binding");return false;
        }
        undo();
        if(from8(editor_tools::actor_material(scene_,std::size_t(actor)))!=createdMaterial){
            log("smoke: undo clear material failed");return false;
        }
        // Shared YMAT assets must appear alongside project descriptors.
        // The picker never edits the original encoded resource.
        auto const shared=sharedMaterialRoot();
        if(!shared.empty() &&
           availableMaterial(shared,"characters/abby/materials/abby.ymat")) {
            refreshMaterialChoices(true);
            updateInspector();
            auto const library=QString("characters/abby/materials/abby.ymat");
            auto const available=material_authoring::list_materials(shared);
            QString selected;
            for(auto const& candidate:available)
                if(candidate==library || candidate.startsWith(library+"@")) {
                    selected=candidate;break;
                }
            auto const index=materialPicker_->findData(selected);
            if(selected.isEmpty() || index<1) {
                log("smoke: shared YMAT entries missing from material picker");
                return false;
            }
            materialPicker_->setCurrentIndex(index);
            if(editor_tools::actor_material(scene_,std::size_t(actor))!=
               utf8(selected)) {
                log("smoke: shared YMAT selection did not persist");return false;
            }
            undo();
            if(editor_tools::actor_material(scene_,std::size_t(actor))!=
               utf8(createdMaterial)) {
                log("smoke: shared material Undo failed");return false;
            }
        }

        // Material picker regression: two PBR descriptors must produce
        // visibly different studio spheres, and a texture-driven descriptor
        // must actually sample its authored Base Color texture.
        namespace ma=material_authoring;
        auto const content=native(dir.filePath("assets"));
        QJsonObject red{{"schema",1},{"name","Red"},{"shader","standard_lit"},
            {"base_color","#d93630"},{"metallic",0.0},{"roughness",0.60},
            {"base_color_texture",""}};
        QJsonObject blue=red;
        blue.insert("name","Blue");
        blue.insert("base_color","#286adb");
        ma::save_descriptor(content,"Materials/Red.ymat",red);
        ma::save_descriptor(content,"Materials/Blue.ymat",blue);
        auto const redSphere=ma::sphere_preview(
            content,"Materials/Red.ymat",96);
        auto const blueSphere=ma::sphere_preview(
            content,"Materials/Blue.ymat",96);
        if(redSphere.isNull() || blueSphere.isNull() ||
           redSphere.size()!=QSize(96,96) ||
           qRed(redSphere.pixel(48,48))<=qBlue(redSphere.pixel(48,48)) ||
           qBlue(blueSphere.pixel(48,48))<=qRed(blueSphere.pixel(48,48)) ||
           redSphere.pixel(48,48)==blueSphere.pixel(48,48) ||
           redSphere.pixel(0,0)!=blueSphere.pixel(0,0)) {
            log("smoke: sphere material PBR color preview mismatch");return false;
        }
        if(!dir.mkpath("assets/Textures"))return false;
        QImage checker(64,64,QImage::Format_RGBA8888);
        for(int y=0;y<64;++y)for(int x=0;x<64;++x)
            checker.setPixelColor(x,y,
                (((x/8)+(y/8))%2)==0?QColor("#ea9e24"):QColor("#2959b8"));
        if(!checker.save(dir.filePath("assets/Textures/checker.png")))return false;
        auto const textured=ma::make_material_for_texture(
            content,"Textures/checker.png");
        auto const textureSphere=ma::sphere_preview(content,textured,96);
        if(textureSphere.isNull() || textureSphere.pixel(48,48)==
           redSphere.pixel(48,48)) {
            log("smoke: texture-driven material sphere preview missing");return false;
        }
        refreshMaterialChoices(true);
        if(!materialPicker_ ||
           materialPicker_->findData("Materials/Red.ymat")<0 ||
           materialPicker_->findData("Materials/Blue.ymat")<0 ||
           materialPicker_->findData(textured)<0) {
            log("smoke: Inspector material picker lost project entries");return false;
        }
        int const materialActor=static_cast<int>(scene_.objects.size()-1);
        chooseObject(materialActor);
        assignMaterial(materialActor,"Materials/Red.ymat");
        if(materialPicker_->currentData().toString()!="Materials/Red.ymat") {
            log("smoke: Material picker does not follow selected scene actor");
            return false;
        }
        auto const blueIndex=materialPicker_->findData(
            "Materials/Blue.ymat");
        materialPicker_->setCurrentIndex(blueIndex); // Actual Qt change signal.
        if(editor_tools::actor_material(scene_,std::size_t(materialActor))!=
           "Materials/Blue.ymat") {
            log("smoke: Material picker did not assign asset");return false;
        }
        undo();
        if(editor_tools::actor_material(scene_,std::size_t(materialActor))!=
           "Materials/Red.ymat") {
            log("smoke: Material choice Undo failed");return false;
        }
        redo();
        if(editor_tools::actor_material(scene_,std::size_t(materialActor))!=
           "Materials/Blue.ymat" ||
           !saveScene() || !openScene(sceneFile) ||
           editor_tools::actor_material(scene_,std::size_t(materialActor))!=
           "Materials/Blue.ymat") {
            log("smoke: Material choice NSCN save/load failed");return false;
        }
        // Verify async worker icon updates, not just the generated preview.
        QElapsedTimer timer;
        timer.start();
        while(!materialSpheres_.contains("Materials/Blue.ymat") &&
              timer.elapsed()<6500) {
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        auto const entry=materialPicker_->findData(
            "Materials/Blue.ymat");
        if(!materialSpheres_.contains("Materials/Blue.ymat") ||
           entry<1 || materialPicker_->itemIcon(entry).isNull()) {
            log("smoke: async material sphere icon missing from picker");
            return false;
        }
        auto* addCharacter=findChild<QAction*>("addCharacterPawnAction");
        if(!addCharacter) {
            log("smoke: Character creation action missing");return false;
        }
        auto const beforeCharacters=scene_.objects.size();
        auto const beforeCharacterComponents=scene_.components.size();
        QFile characterMesh(dir.filePath("assets/character-smoke.obj"));
        if(!characterMesh.open(QIODevice::WriteOnly|QIODevice::Truncate))
            throw std::runtime_error("Cannot write Character smoke model");
        characterMesh.write("v 0 0 0\nv 0 1 0\nv 1 0 0\nf 1 2 3\n");
        characterMesh.close();
        bool modelRequired=false;
        QTimer::singleShot(0,this,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog || dialog->objectName()!="characterModelDialog")return;
            auto* buttons=dialog->findChild<QDialogButtonBox*>();
            auto* field=dialog->findChild<QLineEdit*>("characterModelReference");
            auto* confirm=buttons?buttons->button(QDialogButtonBox::Ok):nullptr;
            if(confirm && field) {
                modelRequired=!confirm->isEnabled();
                field->setText("missing-character-model.ydd");
                confirm->click();
                modelRequired=modelRequired && dialog->isVisible();
            }
            dialog->reject();
        });
        addCharacter->trigger();
        if(!modelRequired || scene_.objects.size()!=beforeCharacters ||
           scene_.components.size()!=beforeCharacterComponents)
            throw std::runtime_error("Model-less Character mutated the scene");

        QTimer::singleShot(0,this,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog || dialog->objectName()!="characterModelDialog")return;
            auto* field=dialog->findChild<QLineEdit*>("characterModelReference");
            auto* buttons=dialog->findChild<QDialogButtonBox*>();
            if(field && buttons) {
                field->setText("character-smoke.obj");
                buttons->button(QDialogButtonBox::Ok)->click();
            }
            if(dialog->isVisible())dialog->reject();
        });
        addCharacter->trigger();
        if(scene_.objects.size()!=beforeCharacters+1 ||
           scene_.components.size()<=beforeCharacterComponents ||
           scene_.objects.back().node.asset!="character-smoke.obj" ||
           !player_character::has_pawn(scene_,scene_.objects.back().node.id) ||
           !collision_authoring::lookup(scene_,scene_.objects.back().node.id)) {
            log("smoke: editor Character archetype creation failed");
            return false;
        }
        undo();
        if(scene_.objects.size()!=beforeCharacters) {
            log("smoke: Character archetype Undo failed");return false;
        }
        redo();
        if(scene_.objects.size()!=beforeCharacters+1 ||
           !player_character::has_pawn(scene_,scene_.objects.back().node.id)) {
            log("smoke: Character archetype Redo failed");return false;
        }
        // Stage 17 regression: compound Collider authoring is one revisioned
        // command. A malicious prepared Scene cannot edit unrelated Entities.
        auto const compositeId=scene_.objects.back().node.id;
        auto const beforeComposite=serialize_scene_v3(scene_);
        {
            auto prepared=std::make_shared<Scene>(scene_);
            auto collider=collision_authoring::for_object(
                *prepared,prepared->objects.back());
            collider.dimensions.x=std::max(.25f,collider.dimensions.x)+.125f;
            collision_authoring::assign(*prepared,compositeId,collider);
            EditorCommand cmd;
            cmd.kind=EditorCommandKind::apply_collider_document;
            cmd.entity_id=compositeId;
            cmd.authored_document=prepared;
            auto receipt=applyCommandsViaApi({{std::move(cmd)},scene_api_revision_});
            if(!receipt.changed)
                throw std::runtime_error("Composite collider revision did not advance");
            auto const edited=serialize_scene_v3(scene_);
            undo();
            if(serialize_scene_v3(scene_)!=beforeComposite)
                throw std::runtime_error("Composite collider Undo failed");
            redo();
            if(serialize_scene_v3(scene_)!=edited)
                throw std::runtime_error("Composite collider Redo failed");
            undo();
        }
        {
            auto malformed=std::make_shared<Scene>(scene_);
            if(malformed->objects.size()<2)
                throw std::runtime_error("Composite security QA requires two actors");
            malformed->objects.front().name="UnrelatedIntrusion";
            malformed->objects.back().name="PawnComposite";
            EditorCommand cmd;
            cmd.kind=EditorCommandKind::apply_player_blueprint_document;
            cmd.entity_id=compositeId;
            cmd.authored_document=malformed;
            bool rejected=false;
            auto const revision=scene_api_revision_;
            try {applyCommandsViaApi({{cmd},revision});}
            catch(std::invalid_argument const&) {rejected=true;}
            if(!rejected || scene_api_revision_!=revision ||
               serialize_scene_v3(scene_)!=beforeComposite)
                throw std::runtime_error("Composite Player Blueprint scope bypass");
            malformed->objects.front().name=scene_.objects.front().name;
            cmd.authored_document=malformed;
            if(!applyCommandsViaApi({{cmd},scene_api_revision_}).changed)
                throw std::runtime_error("Player Blueprint command did not commit");
            undo();
            if(serialize_scene_v3(scene_)!=beforeComposite)
                throw std::runtime_error("Player Blueprint composite Undo failed");
        }
        // Scene and XML Material transactions must obey one Ctrl+Z timeline.
        if(auto assets=engine_api_registry_->resolve<IEditorAssetTransactionsApi>(
            "engine.editor.assets",api::ApiContext::editor)) {
            auto const ref=std::string("Materials/Blue.ymat");
            auto snapshot=assets->read(ref);
            auto xml=snapshot.xml;
            auto const closing=xml.rfind("</");
            if(closing==std::string::npos)
                throw std::runtime_error("XML Material lacks root closing tag");
            xml.insert(closing,"<!-- stage17_scene_asset_undo_smoke -->");
            auto assetReceipt=assets->replaceYmatXml(ref,xml,snapshot.revision);
            if(!assetReceipt.changed)
                throw std::runtime_error("Asset transaction not recorded");
            EditorCommand rename;
            rename.kind=EditorCommandKind::rename;
            rename.entity_id=compositeId;
            rename.text="PawnAfterMaterial";
            if(!applyCommandsViaApi({{rename},scene_api_revision_}).changed)
                throw std::runtime_error("Scene command not recorded after Asset");
            undo(); // first revert scene
            if(scene_.objects.back().name=="PawnAfterMaterial" ||
               assets->read(ref).revision!=assetReceipt.after_revision)
                throw std::runtime_error("Mixed authoring Undo reversed wrong item");
            undo(); // next revert asset
            if(assets->read(ref).revision!=snapshot.revision)
                throw std::runtime_error("Mixed authoring Undo failed to restore XML");
            redo(); // asset first
            if(assets->read(ref).revision!=assetReceipt.after_revision)
                throw std::runtime_error("Mixed authoring Redo failed on XML");
            redo(); // then scene
            if(scene_.objects.back().name!="PawnAfterMaterial")
                throw std::runtime_error("Mixed authoring Redo reversed wrong item");
            undo();undo(); // QA leaves original scene and material untouched
            if(assets->read(ref).revision!=snapshot.revision)
                throw std::runtime_error("Mixed authoring QA leaked asset edit");
        }else throw std::runtime_error("Asset Transactions API unavailable in smoke");
        // Same independent benchmark used by --viewport-stress-smoke.
        // Report real paintEvent timings; QWidget::grab includes substantial
        // Qt headless capture overhead and is not a valid FPS metric.
        auto stress=runViewportNavigationStress();
        log(QString("Viewport %1 actors + %2 components: paint p50=%3 ms, "
            "p95=%4 ms, p99=%5 ms (CPU proxy, 960x540)")
            .arg(stress.actor_count).arg(stress.component_count)
            .arg(stress.paint_p50_ms,0,'f',2)
            .arg(stress.paint_p95_ms,0,'f',2)
            .arg(stress.paint_p99_ms,0,'f',2));
        return outlinerDock_ && detailsDock_ && contentDock_ && dependencyDock_ &&
               browser_ && viewport_;
    } catch(std::exception const& e) {
        auto const failure="smoke: "+from8(e.what());
        log(failure);
        qWarning().noquote()<<failure;
        return false;
    }
}

bool QtEditorWindow::runVisualPrefabGpuSmoke() {
#ifdef _WIN32
    try {
        if(file_.empty() || scene_.version!=3)
            throw std::runtime_error("Specify a valid Scene V3 using --scene");
        if(qEnvironmentVariableIsSet("NORTHSTARCPP_QA_ISOLATE_VISUAL")) {
            auto const originals=visual_prefab::links(scene_);
            if(originals.empty())
                throw std::runtime_error("No visual prefab to isolate");
            auto it=std::find_if(scene_.objects.begin(),scene_.objects.end(),
                [&](SceneObject const& o){return o.node.id==originals.front().first;});
            if(it==scene_.objects.end())
                throw std::runtime_error("Visual prefab owner is missing");
            Scene isolated;isolated.version=3;isolated.name="Visual Prefab GPU QA";
            auto actor=*it;
            actor.node.parent=0;
            actor.node.collision=false;
            actor.mass=0.f;
            actor.position={0.f,0.f,0.f};
            isolated.objects.push_back(std::move(actor));
            for(auto const& c:scene_.components)
                if(c.entity_id==originals.front().first &&
                   (c.type==player_blueprint::mesh_type ||
                    c.type==visual_prefab::component_type))
                    isolated.components.push_back(c);
            validate_scene(isolated);
            scene_=std::move(isolated);
            viewport_->setScene(&scene_);
            updateAll();
        }
        auto const bindings=visual_prefab::links(scene_);
        if(bindings.empty())
            throw std::runtime_error("Scene has no authored visual prefab binding");
        auto owner=std::find_if(scene_.objects.begin(),scene_.objects.end(),
            [&](SceneObject const& object) {
                return object.node.id==bindings.front().first;
            });
        if(owner==scene_.objects.end())
            throw std::runtime_error("Visual prefab owner Entity does not exist");
        auto const index=static_cast<int>(owner-scene_.objects.begin());
        viewport_->setDrawMode(QtEditorViewport::DrawMode::EngineGpu);
        QCoreApplication::processEvents();
        if(!viewport_->gpuActive())
            throw std::runtime_error("Native GPU viewport could not initialize");
        viewport_->setShowCollisions(false);
        try {
            northstarcpp::AssetStore modelAssets;
            modelAssets.mount_project_assets(file_.parent_path(),
                sharedMaterialRoot());
            auto const model=modelAssets.load_drawable(owner->node.asset);
            std::cout<<"Visual Prefab native bounds: "
                <<model.bounds_min[0]<<","<<model.bounds_min[1]<<","
                <<model.bounds_min[2]<<" -> "<<model.bounds_max[0]<<","
                <<model.bounds_max[1]<<","<<model.bounds_max[2]
                <<std::endl;
        }catch(std::exception const& e) {
            std::cerr<<"Visual Prefab optional bounds: "<<e.what()<<std::endl;
        }
        chooseObject(index);
        viewport_->frameSelected();
        if(!viewport_->renderGpuNow())
            throw std::runtime_error("No native GPU frame completed");
        auto const stats=viewport_->gpuAssetSummary();
        std::cout<<"Visual Prefab GPU assets: "<<stats.toStdString()<<std::endl;
        auto const pose=viewport_->camera().pose;
        std::cout<<"Visual Prefab QA camera: "<<pose.position.x<<","<<pose.position.y<<","<<pose.position.z<<" yaw="<<pose.yaw<<" pitch="<<pose.pitch<<std::endl;
        auto const meshCount=QRegularExpression(
            R"(Native meshes: ([0-9]+))").match(stats);
        if(!meshCount.hasMatch() || meshCount.captured(1).toInt()<1)
            throw std::runtime_error(
                ("No real native mesh in GPU frame: "+stats).toStdString());
        auto const& actor=scene_.objects[std::size_t(index)];
        Vector3 const center{actor.position.x,
            actor.position.y+actor.size*.45f,actor.position.z};
        auto const projected=viewport_->camera().project(
            center,float(viewport_->width()),float(viewport_->height()));
        if(!projected)
            throw std::runtime_error("Visual actor is outside the QA camera");
        QPointF const point(projected->x,projected->y);
        if(!viewport_->rect().contains(point.toPoint()))
            throw std::runtime_error("Projected actor is outside the GPU viewport");
        chooseObject(-1);
        auto const global=QPointF(viewport_->mapToGlobal(point.toPoint()));
        QMouseEvent press(QEvent::MouseButtonPress,point,global,
            Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&press);
        QMouseEvent release(QEvent::MouseButtonRelease,point,global,
            Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(viewport_,&release);
        for(int i=0;i<40 && selection_!=index;++i) {
            QCoreApplication::processEvents(QEventLoop::AllEvents,20);
            QThread::msleep(15);
        }
        auto const dpi=viewport_->devicePixelRatioF();
        std::cout<<"Visual Prefab GPU: native_meshes="<<meshCount.captured(1).toStdString()
            <<" owner="<<bindings.front().first
            <<" picked="<<selection_
            <<" expected="<<index
            <<" dpi="<<dpi
            <<" logical_size="<<viewport_->width()<<"x"<<viewport_->height()
            <<" status="<<(selection_==index?"PASS":"FAIL")
            <<std::endl;
        auto const capture=qgetenv("NORTHSTARCPP_QA_CAPTURE");
        if(!capture.isEmpty()) {
            QCoreApplication::processEvents();
            auto* screen=windowHandle()?windowHandle()->screen():
                QApplication::primaryScreen();
            bool captured=false;
            if(screen) {
                // Capture the DWM-composited desktop rectangle, not the Qt
                // PrintWindow content of a native child GPU swapchain.
                auto const origin=mapToGlobal(QPoint(0,0));
                auto pixmap=screen->grabWindow(0,origin.x(),origin.y(),
                                               width(),height());
                captured=!pixmap.isNull() &&
                    pixmap.save(QString::fromUtf8(capture),"PNG");
            }
            std::cout<<"Visual Prefab GPU window capture: "
                     <<(captured?"PASS":"FAIL")<<" path="
                     <<capture.constData()<<std::endl;
        }
        viewport_->setDrawMode(QtEditorViewport::DrawMode::Shaded);
        return selection_==index;
    }catch(std::exception const& e) {
        std::cerr<<"Visual Prefab GPU: "<<e.what()<<std::endl;
        return false;
    }
#else
    return false;
#endif
}

bool QtEditorWindow::runGpuSmoke(QString const& root) {
#ifdef _WIN32
    if(!runSmoke(root))return false;
    // Pixel regression for Game View's unbound pawn helpers. The crop
    // excludes the persistent proxy warning/footer and keeps actual scene
    // pixels, so a missing marker cannot pass just because a flag changed.
    try {
        QtEditorViewport markerViewport;
        markerViewport.resize(640,480);
        markerViewport.setShowGrid(false);
        markerViewport.setShowGizmos(false);
        markerViewport.setShowSelectionOutline(false);
        markerViewport.setShowCollisions(false);
        Scene fixture;
        fixture.version=3;
        SceneObject pawn;
        pawn.name="GameViewMarkerSmoke";
        pawn.size=2.f;
        pawn.color=0x649ac8;
        pawn.node.id=1;
        pawn.node.visible=true;
        pawn.node.scale={1.f,1.f,1.f};
        SceneComponentBlob pawnComponent;
        pawnComponent.entity_id=1;
        pawnComponent.type=player_character::pawn_type;
        pawnComponent.version=1;
        fixture.objects.push_back(pawn);
        fixture.components.push_back(pawnComponent);
        markerViewport.setScene(&fixture);
        markerViewport.frameAll();
        auto scenePixels=[&] {
            QImage image(markerViewport.size(),QImage::Format_ARGB32);
            image.fill(Qt::transparent);
            markerViewport.render(&image);
            return image.copy(QRect(0,128,640,304));
        };
        const auto editorMarker=scenePixels();
        markerViewport.setGameView(true);
        const auto gameMarker=scenePixels();
        fixture.objects.clear();
        fixture.components.clear();
        markerViewport.setScene(&fixture);
        const auto empty=scenePixels();
        if(empty.isNull() || editorMarker==empty || gameMarker!=empty)
            throw std::runtime_error("Game View leaked an unbound pawn helper into the proxy image");
        pawn.node.asset="Meshes/smoke.obj";
        fixture.objects.push_back(pawn);
        fixture.components.push_back(pawnComponent);
        markerViewport.setScene(&fixture);
        if(scenePixels()==empty)
            throw std::runtime_error("Game View hid a bound mesh proxy");
        fixture.objects.front().node.asset.clear();
        fixture.components.clear();
        markerViewport.setScene(&fixture);
        if(scenePixels()==empty)
            throw std::runtime_error("Game View hid ordinary scene geometry");
        log("smoke: Game View pawn marker pixel regression PASS");
    }catch(std::exception const& error) {
        log("smoke: "+QString::fromUtf8(error.what()));
        return false;
    }
    // Native visual acceptance: a real original YDD, its section YMAT
    // references and decoded YTD textures must reach the GPU renderer.
    bool const nativeFixture=fs::is_regular_file(
        sharedMaterialRoot()/"models/skydome.ydd");
    if(nativeFixture)
        createActor("models/skydome.ydd@skydome_high",{7.f,1.f,7.f});
    viewport_->setDrawMode(QtEditorViewport::DrawMode::EngineGpu);
    QCoreApplication::processEvents();
    QFile diagnostic(QDir(QCoreApplication::applicationDirPath()).filePath(
        "gpu_surface_smoke.log"));
    bool const diagnosticsEnabled=diagnostic.open(
        QIODevice::WriteOnly|QIODevice::Truncate);
    if(diagnosticsEnabled)diagnostic.write(
        ("Active: "+QString::number(viewport_->gpuActive())+
        "\nStatus: "+statusBar()->currentMessage()+"\n").toUtf8());
    diagnostic.flush();
    if(!viewport_->gpuActive()) {
        qWarning() << "GPU QA: initialization failed:"
                   << statusBar()->currentMessage();
        log("smoke: engine.render GPU surface initialization failed");
        return false;
    }
    // Native GPU swapchains own a separate HWND. Verify that the icon
    // toolbar is a visible native sibling above the swapchain in Win32 Z-order.
    auto* chrome=viewport_->findChild<QWidget*>("viewportOverlayToolbar");
    auto* surface=viewport_->findChild<QWidget*>("engineGpuSurface");
    bool overlayOnTop=false;
    if(chrome && surface && chrome->isVisible() && surface->isVisible() &&
       chrome->testAttribute(Qt::WA_NativeWindow)) {
        const HWND chromeHwnd=reinterpret_cast<HWND>(chrome->winId());
        const HWND gpuHwnd=reinterpret_cast<HWND>(surface->winId());
        if(GetParent(chromeHwnd)==GetParent(gpuHwnd)) {
            for(HWND above=GetWindow(gpuHwnd,GW_HWNDPREV);
                above;above=GetWindow(above,GW_HWNDPREV)) {
                if(above==chromeHwnd){overlayOnTop=true;break;}
            }
        }
    }
    if(!overlayOnTop) {
        log("smoke: icon viewport toolbar is behind native GPU HWND");
        viewport_->setDrawMode(QtEditorViewport::DrawMode::Shaded);
        return false;
    }
    auto const rendered=viewport_->renderGpuNow();
    auto const stats=viewport_->gpuAssetSummary();
    if(diagnosticsEnabled) {
        diagnostic.write(("Draw: "+QString::number(rendered)+"\nStatus: "+
             statusBar()->currentMessage()+"\nAssets: "+stats+"\n").toUtf8());
        diagnostic.flush();
    }
    bool nativeDrawOk=true;
    if(nativeFixture && rendered) {
        auto const mesh=QRegularExpression(R"(Native meshes: ([0-9]+))").match(stats);
        auto const batches=QRegularExpression(R"(Materials: ([0-9]+))").match(stats);
        auto const textures=QRegularExpression(R"(Textured: ([0-9]+))").match(stats);
        nativeDrawOk=mesh.hasMatch() && mesh.captured(1).toUInt()>0 &&
            batches.hasMatch() && batches.captured(1).toUInt()>0 &&
            textures.hasMatch() && textures.captured(1).toUInt()>0;
        if(!nativeDrawOk)
            log("smoke: YDD/YMAT/YTD did not reach GPU: "+stats);
    }
    // Verify real native submissions, not only checked actions. The GPU
    // surface has just been created, so its telemetry ring has ample room.
    bool previewControlsOk=true;
    if(rendered) {
        const auto savedPose=viewport_->camera().pose;
        const bool savedRealtime=viewport_->realtime();
        const bool savedGameView=viewport_->gameView();
        const bool savedGrid=viewport_->showGrid();
        const bool savedGizmos=viewport_->showGizmos();
        const bool savedOutline=viewport_->showSelectionOutline();
        const bool savedCollisions=viewport_->showCollisions();
        try {
            const auto sceneBefore=serialize_scene_v3(scene_);
            const auto revisionBefore=scene_api_revision_;
            const auto historyBefore=authoring_cursor_;
            auto frames=[&] {return viewport_->cpuSubmissionQuantiles().samples;};
            if(frames()>ViewportFrameProfile::capacity-32u)
                throw std::runtime_error("GPU preview smoke telemetry is already saturated");
            // Pump Qt between short waits: timer delivery and native GPU
            // completion remain live, without accepting operator input.
            auto pumpUntil=[&](auto const& ready,int timeoutMs) {
                QElapsedTimer clock;clock.start();
                do {
                    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents,5);
                    if(!viewport_->gpuActive() ||
                       frames()>=ViewportFrameProfile::capacity)return false;
                    if(ready())return true;
                    QThread::msleep(2);
                }while(clock.elapsed()<timeoutMs);
                return false;
            };
            auto settle=[&] {
                auto previous=frames();
                QElapsedTimer quiet;quiet.start();
                return pumpUntil([&] {
                    const auto current=frames();
                    if(current!=previous){previous=current;quiet.restart();}
                    return quiet.elapsed()>=100;
                },2000);
            };
            auto remainsIdle=[&] {
                const auto expected=frames();
                QElapsedTimer quiet;quiet.start();
                const bool observed=pumpUntil([&] {
                    return frames()!=expected || quiet.elapsed()>=120;
                },1000);
                return observed && frames()==expected;
            };
            viewport_->setRealtime(false);
            viewport_->setGameView(false);
            if(!settle() || !remainsIdle())
                throw std::runtime_error("Realtime off continued submitting idle GPU frames");
            const auto beforeRealtime=frames();
            viewport_->setRealtime(true);
            if(!pumpUntil([&] {return frames()>=beforeRealtime+2u;},2000))
                throw std::runtime_error("Realtime on did not submit two native GPU frames");
            const auto afterRealtime=frames();
            viewport_->setRealtime(false);
            if(!settle() || !remainsIdle())
                throw std::runtime_error("Disabling Realtime did not return to idle rendering");
            const auto afterStopped=frames();

            auto movedPose=savedPose;
            movedPose.position.x+=0.25f;
            viewport_->setCameraPose(movedPose);
            if(!pumpUntil([&] {return frames()>afterStopped;},2000))
                throw std::runtime_error("Camera change did not redraw with Realtime off");
            if(viewport_->realtime())
                throw std::runtime_error("Camera redraw unexpectedly enabled Realtime");
            const auto beforeGameView=frames();
            viewport_->setGameView(true);
            if(!pumpUntil([&] {return frames()>beforeGameView;},2000) ||
               !viewport_->gameView() || viewport_->gizmoGeometry().visible)
                throw std::runtime_error("Game View did not complete an overlay-free GPU draw");
            if(viewport_->showGrid()!=savedGrid ||
               viewport_->showGizmos()!=savedGizmos ||
               viewport_->showSelectionOutline()!=savedOutline ||
               viewport_->showCollisions()!=savedCollisions)
                throw std::runtime_error("Game View changed saved overlay preferences");
            const auto beforeRestore=frames();
            viewport_->setGameView(false);
            if(!pumpUntil([&] {return frames()>beforeRestore;},2000))
                throw std::runtime_error("Leaving Game View did not redraw native overlays");
            if(serialize_scene_v3(scene_)!=sceneBefore ||
               scene_api_revision_!=revisionBefore ||
               authoring_cursor_!=historyBefore)
                throw std::runtime_error("GPU preview controls changed the authored scene or history");
            if(diagnosticsEnabled) {
                diagnostic.write(QString(
                    "Preview controls: PASS | off=%1 realtime=%2 stopped=%3 final=%4\n")
                    .arg(qulonglong(beforeRealtime)).arg(qulonglong(afterRealtime))
                    .arg(qulonglong(afterStopped)).arg(qulonglong(frames())).toUtf8());
                diagnostic.flush();
            }
            log("smoke: native GPU Realtime off/on/off, camera redraw and Game View PASS");
        }catch(std::exception const& error) {
            previewControlsOk=false;
            log("smoke: GPU preview controls failed: "+QString::fromUtf8(error.what()));
            if(diagnosticsEnabled) {
                diagnostic.write(("Preview controls: FAIL | "+
                    QString::fromUtf8(error.what())+"\n").toUtf8());
                diagnostic.flush();
            }
        }
        viewport_->setGameView(savedGameView);
        viewport_->setShowGrid(savedGrid);
        viewport_->setShowGizmos(savedGizmos);
        viewport_->setShowSelectionOutline(savedOutline);
        viewport_->setShowCollisions(savedCollisions);
        viewport_->setCameraPose(savedPose);
        viewport_->setRealtime(savedRealtime);
    }
    viewport_->setDrawMode(QtEditorViewport::DrawMode::Shaded);
    if(!rendered) {
        qWarning() << "GPU QA: frame draw failed:"
                   << statusBar()->currentMessage();
        log("smoke: native GPU draw failed");
    }
    return rendered && nativeDrawOk && previewControlsOk;
#else
    Q_UNUSED(root);
    log("GPU HWND provider is Windows-only; a portable GPU surface is pending.");
    return false;
#endif
}
}
