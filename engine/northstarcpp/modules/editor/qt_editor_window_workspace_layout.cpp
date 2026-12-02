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
namespace {
// Let Qt validate its own versioned state on an unshown window. Missing docks
// are supported by restoreState/restoreDockWidget, so no live editor widgets
// or serialized-format assumptions are needed for this preflight.
QByteArray validatedEditorLayoutState(QVariant const& layout,
                                     QMainWindow::DockOptions options) {
    auto const snapshot=layout.toMap();
    auto const state=snapshot.isEmpty()?layout.toByteArray():
        snapshot.value("State").toByteArray();
    if(state.isEmpty())return {};
    QMainWindow validator;
    validator.setAttribute(Qt::WA_DontShowOnScreen);
    validator.setDockOptions(options);
    return validator.restoreState(state,1)?state:QByteArray{};
}
} // namespace
// Workspace layout and preferences are isolated from actor/scene authoring.
QSettings QtEditorWindow::editorSettings(char const* application) {
    // Use the isolated INI profile during GUI tests and native settings normally.
    return QSettings(QSettings::defaultFormat(),QSettings::UserScope,
                     "KaylasSystems",QString::fromLatin1(application));
}

QVariantMap QtEditorWindow::captureEditorLayout() const {
    QStringList tabs;
    for(int i=2;i<=9;++i) {
        auto const id=QString("contentDockInstance%1").arg(i);
        if(findChild<QDockWidget*>(id,Qt::FindDirectChildrenOnly))tabs.append(id);
    }
    return {{"State",immersiveViewport_?immersiveWorkspaceBefore_:saveState(1)},
            {"ContentBrowserTabs",tabs}};
}

bool QtEditorWindow::restoreEditorLayout(QVariant const& layout) {
    auto const snapshot=layout.toMap();
    auto const state=validatedEditorLayoutState(layout,dockOptions());
    if(state.isEmpty())return false;
    auto const current=saveState(1);
    if(!restoreState(state,1)) {
        if(saveState(1)!=current)restoreState(current,1);
        return false;
    }
    if(snapshot.contains("ContentBrowserTabs")) {
        // restoreState leaves placeholders for panels created on demand.
        auto const tabs=snapshot.value("ContentBrowserTabs").toStringList();
        for(int i=2;i<=9;++i) {
            auto const id=QString("contentDockInstance%1").arg(i);
            auto* dock=findChild<QDockWidget*>(id,Qt::FindDirectChildrenOnly);
            if(!tabs.contains(id))delete dock;
            else if(!dock)createContentBrowserTab(id,false,true);
        }
    }
    ++editorLayoutRevision_;
    if(contentDrawer_)contentDrawer_->hide();
    // Older layouts could float docks which are now embedded-only.
    for(auto* dock:findChildren<QDockWidget*>(QString{},Qt::FindDirectChildrenOnly)) {
        if(!dock->isFloating() || dock->features().testFlag(QDockWidget::DockWidgetFloatable))
            continue;
        bool const hidden=dock->isHidden();
        dock->setFloating(false);
        dock->setVisible(!hidden);
    }
    return true;
}

bool QtEditorWindow::switchEditorLayout(QVariant const& layout) {
    if(playSurface_ && !pieEjected_)return false;
    // Reject before exiting immersive mode or changing the previous layout.
    if(validatedEditorLayoutState(layout,dockOptions()).isEmpty())return false;
    auto const previous=captureEditorLayout();
    bool const wasImmersive=immersiveViewport_;
    if(wasImmersive)toggleImmersiveViewport();
    if(!restoreEditorLayout(layout)) {
        if(wasImmersive)toggleImmersiveViewport();
        return false;
    }
    if(previous!=captureEditorLayout())
        editorSettings()
            .setValue("Workspace/PreviousLayoutState",previous);
    return true;
}

void QtEditorWindow::applyDefaultEditorLayout() {
    if(immersiveViewport_)toggleImmersiveViewport();
    if(contentDrawer_)contentDrawer_->hide();
    auto const revision=++editorLayoutRevision_;
    // The right column spans the window so a short viewport never pushes
    // the Details controls into the Content Browser's dock area.
    for(auto* dock:findChildren<QDockWidget*>(QString{},Qt::FindDirectChildrenOnly))
        dock->hide();
    // Old sessions tabified Outliner with Place Actors and Details with
    // diagnostics. Detach the core three before splitting or Qt can silently
    // add a tab instead of the requested vertical Outliner/Details division.
    for(auto* dock:{outlinerDock_,detailsDock_,contentDock_,placeActorsDock_})
        if(dock)removeDockWidget(dock);
    if(placeActorsDock_) {
        addDockWidget(Qt::LeftDockWidgetArea,placeActorsDock_);
        placeActorsDock_->hide();
    }
    auto dockTo=[this](QDockWidget* dock,Qt::DockWidgetArea area) {
        if(!dock)return;
        if(dock->isFloating())dock->setFloating(false);
        addDockWidget(area,dock);
        dock->show();
    };
    setCorner(Qt::BottomRightCorner,Qt::RightDockWidgetArea);
    dockTo(outlinerDock_,Qt::RightDockWidgetArea);
    dockTo(detailsDock_,Qt::RightDockWidgetArea);
    splitDockWidget(outlinerDock_,detailsDock_,Qt::Vertical);
    dockTo(contentDock_,Qt::BottomDockWidgetArea);
    if(outlinerDock_)outlinerDock_->raise();
    if(detailsDock_)detailsDock_->raise();
    if(contentDock_)contentDock_->raise();
    for(auto* bar:findChildren<QToolBar*>(QString{},Qt::FindDirectChildrenOnly))
        bar->show();
    // Size docks after layout activation, not during an incomplete resize.
    QTimer::singleShot(0,this,[this,revision] {
        if(revision!=editorLayoutRevision_ || immersiveViewport_ ||
           (playSurface_ && !pieEjected_) || !outlinerDock_ || !detailsDock_ ||
           !contentDock_)return;
        resizeDocks({outlinerDock_},{320},Qt::Horizontal);
        resizeDocks({outlinerDock_,detailsDock_},{260,500},Qt::Vertical);
        resizeDocks({contentDock_},{std::clamp(height()/3,190,320)},Qt::Vertical);
    });
    if(isVisible())statusBar()->showMessage("Level Editing layout restored",3500);
}
void QtEditorWindow::applyAssetEditorLayout() {
    if(immersiveViewport_)toggleImmersiveViewport();
    if(contentDrawer_)contentDrawer_->hide();
    auto const revision=++editorLayoutRevision_;
    for(auto* dock:findChildren<QDockWidget*>(QString{},Qt::FindDirectChildrenOnly))
        dock->hide();
    auto dockTo=[this](QDockWidget* dock,Qt::DockWidgetArea area) {
        if(!dock)return;
        if(dock->isFloating())dock->setFloating(false);
        removeDockWidget(dock);
        addDockWidget(area,dock);
        dock->show();
        dock->raise();
    };
    dockTo(contentDock_,Qt::LeftDockWidgetArea);
    dockTo(detailsDock_,Qt::RightDockWidgetArea);
    for(auto* bar:findChildren<QToolBar*>(QString{},Qt::FindDirectChildrenOnly))
        bar->show();
    if(browser_)browser_->focusSearch();
    statusBar()->showMessage("Asset Editing: Content / Viewport / Details",3500);
    QTimer::singleShot(0,this,[this,revision] {
        if(revision==editorLayoutRevision_ && !immersiveViewport_ &&
           (!playSurface_ || pieEjected_) && contentDock_ && detailsDock_)
            resizeDocks({contentDock_,detailsDock_},{360,340},Qt::Horizontal);
    });
}
void QtEditorWindow::toggleImmersiveViewport() {
    if(embeddedPlay_)return; // Play already owns fullscreen UI state.
    if(!immersiveViewport_) {
        immersiveWorkspaceBefore_=saveState(1);
        immersiveViewport_=true;
        for(auto* dock:findChildren<QDockWidget*>())dock->hide();
        for(auto* bar:findChildren<QToolBar*>())bar->hide();
        if(viewport_)viewport_->setFocus(Qt::OtherFocusReason);
        statusBar()->showMessage("Immersive Viewport — F11 to restore panels",5000);
    } else {
        immersiveViewport_=false;
        if(!immersiveWorkspaceBefore_.isEmpty())
            restoreState(immersiveWorkspaceBefore_,1);
        immersiveWorkspaceBefore_.clear();
        statusBar()->showMessage("Editor panels restored",3000);
    }
    if(auto* action=findChild<QAction*>("immersiveViewportAction"))
        action->setChecked(immersiveViewport_);
}

void QtEditorWindow::restoreWorkspace() {
    auto settings=editorSettings();
    auto geometry=settings.value("Workspace/Geometry").toByteArray();
    auto const state=settings.value("Workspace/State").toByteArray();
    QVariantMap const snapshot{{"State",state}, {"ContentBrowserTabs",
        settings.value("Workspace/ContentBrowserTabs").toStringList()}};
    if(!geometry.isEmpty())restoreGeometry(geometry);
    // Migrate legacy defaults once, keeping the older layout recoverable.
    constexpr int kLayoutVersion=3;
    if(settings.value("Workspace/ErgonomicLayoutVersion",0).toInt()<kLayoutVersion) {
        if(!state.isEmpty())
            settings.setValue("Workspace/PreviousLayoutState",snapshot);
        applyDefaultEditorLayout();
        settings.setValue("Workspace/ErgonomicLayoutVersion",kLayoutVersion);
    } else if(!restoreEditorLayout(snapshot)) {
        applyDefaultEditorLayout();
    }
    configuredPlayerPath_=settings.value("Game/PlayerExecutable").toString();
    if(exploreModeAction_)
        exploreModeAction_->setChecked(settings.value("Game/Explore",false).toBool());
    if(fpsModeAction_ && !exploreModeAction_->isChecked())
        fpsModeAction_->setChecked(settings.value("Game/FPS",false).toBool());
    if(viewport_) {
        auto* viewport=viewport_;
        viewport->setFlySpeed(settings.value("Viewport/FlySpeed",12.).toFloat());
        applyCameraValues(viewport,settings.value("Viewport/Camera"));
        auto restoreToggle=[this,&settings](char const* id,char const* key,bool fallback) {
            if(auto* action=findChild<QAction*>(id))
                action->setChecked(settings.value(key,fallback).toBool());
        };
        if(auto* grid=findChild<QCheckBox*>("viewportGridToggle"))
            grid->setChecked(settings.value("Viewport/Grid",true).toBool());
        restoreToggle("viewportShowGizmosAction","Viewport/ShowGizmos",true);
        restoreToggle("viewportShowSelectionAction","Viewport/SelectionOutline",true);
        restoreToggle("viewportShowCollidersAction","Viewport/ShowCollisions",false);
        restoreToggle("viewportRealtimeAction","Viewport/Realtime",false);
        restoreToggle("viewportLocalSpaceAction","Viewport/GizmoLocal",false);
        for(int i=0;i<7;++i) {
            static constexpr std::array<char const*,7> actions{{
                "viewportPreviewSkylight","viewportPreviewDirectional",
                "viewportPreviewShadows","viewportPreviewFog",
                "viewportPreviewPostFX","viewportPreviewExposure",
                "viewportPreviewReflections"}};
            const bool enabled=settings.value(
                QString("Viewport/Lighting/%1").arg(i),true).toBool();
            if(auto* action=findChild<QAction*>(actions[std::size_t(i)]))
                action->setChecked(enabled);
            else viewport_->setLightingPreview(i,enabled);
        }

        // Transform steps and independent snap toggles persist without
        // creating a second editor configuration outside QSettings.
        gizmoOptions_.use_per_mode_snaps=true;
        for(auto const& entry:std::array<std::tuple<char const*,char const*,
                bool*,float*,char const*,char const*>,3>{{
                {"viewportGridSnapAction","Translation",
                    &gizmoOptions_.translation_snap,&gizmoOptions_.translation_step,
                    "Grid",""},
                {"viewportRotateSnapAction","Rotation",
                    &gizmoOptions_.rotation_snap,&gizmoOptions_.rotation_step,
                    "Angle"," deg"},
                {"viewportScaleSnapAction","Scale",
                    &gizmoOptions_.scale_snap,&gizmoOptions_.scale_step,
                    "Scale",""}}}) {
            auto const name=std::get<1>(entry);
            auto const base=QString("Viewport/Snap/")+name;
            auto* enabled=std::get<2>(entry);
            auto* step=std::get<3>(entry);
            *enabled=settings.value(base+"/Enabled",false).toBool();
            *step=std::clamp(settings.value(base+"/Step",*step).toFloat(),
                             .01f,1000.f);
            if(auto* action=findChild<QAction*>(std::get<0>(entry))) {
                action->setChecked(*enabled);
                action->setText(QString(std::get<4>(entry))+" "+
                    QString::number(*step)+std::get<5>(entry));
            }
        }

        if(auto* speed=findChild<QDoubleSpinBox*>("viewportFlySpeed"))
            speed->setValue(viewport->flySpeed());
        if(auto* fov=findChild<QDoubleSpinBox*>("viewportCameraFov"))
            fov->setValue(viewport->camera().pose.fov_y_degrees);
        if(auto* nearClipInput=findChild<QDoubleSpinBox*>("viewportCameraNearClip"))
            nearClipInput->setValue(viewport->camera().pose.near_plane);
        const int drawing=std::clamp(
            settings.value("Viewport/DrawMode",3).toInt(),0,4);
#ifdef _WIN32
        const bool upgraded=settings.value(
            "Viewport/NativeAssetRenderingV2",false).toBool();
        const int preferred=!upgraded && drawing==0?3:drawing;
        settings.setValue("Viewport/NativeAssetRenderingV2",true);
#else
        const int preferred=drawing==3?0:drawing;
#endif
        const int viewType=std::clamp(
            settings.value("Viewport/ViewType",0).toInt(),0,6);
        const int gizmoMode=std::clamp(
            settings.value("Viewport/TransformTool",0).toInt(),-1,2);
        // These commands must execute after Qt has created its native
        // surface, and after the camera bookmark/pose has been restored.
        QTimer::singleShot(0,viewport,[this,preferred,viewType,gizmoMode] {
            if(!viewport_)return;
            viewport_->setDrawMode(
                static_cast<QtEditorViewport::DrawMode>(preferred));
            if(auto* mode=findChild<QComboBox*>("viewportDrawMode")) {
                const int actual=int(viewport_->drawMode());
                const int index=actual==4?1:actual==1?2:
                    actual==2?3:actual==3?4:0;
                QSignalBlocker guard(mode);
                mode->setCurrentIndex(index);
            }
            if(auto* type=findChild<QAction*>(
                    QString("viewportViewTypeAction%1").arg(viewType)))
                type->trigger();
            if(auto* tool=findChild<QAction*>(
                    gizmoMode<0?"viewportSelectAction":
                    gizmoMode==0?"viewportMoveAction":
                    gizmoMode==1?"viewportRotateAction":"viewportScaleAction"))
                tool->trigger();
        });
    }
}
void QtEditorWindow::persistWorkspace() const {
    auto settings=editorSettings();
    settings.setValue("Workspace/Geometry",saveGeometry());
    auto const layout=captureEditorLayout();
    settings.setValue("Workspace/ContentBrowserTabs",layout.value("ContentBrowserTabs"));
    settings.setValue("Workspace/State",layout.value("State"));
    settings.setValue("Viewport/FlySpeed",viewport_->flySpeed());
    settings.setValue("Viewport/Grid",viewport_->showGrid());
    settings.setValue("Viewport/DrawMode",int(viewport_->preferredDrawMode()));
    settings.setValue("Viewport/ViewType",viewport_->viewType());
    // Keep the free Perspective camera independent of any temporary
    // ortho view so a subsequent launch never starts looking down.
    auto perspectiveCamera=viewport_->camera();
    perspectiveCamera.pose=viewport_->perspectivePose();
    settings.setValue("Viewport/Camera",cameraValues(perspectiveCamera));
    settings.setValue("Viewport/ShowGizmos",viewport_->showGizmos());
    settings.setValue("Viewport/SelectionOutline",viewport_->showSelectionOutline());
    settings.setValue("Viewport/ShowCollisions",viewport_->showCollisions());
    settings.setValue("Viewport/Realtime",viewport_->realtime());
    settings.setValue("Viewport/GizmoLocal",gizmoOptions_.local);
    for(int i=0;i<7;++i)
        settings.setValue(QString("Viewport/Lighting/%1").arg(i),
                          viewport_->lightingPreview(i));
    settings.setValue("Viewport/Snap/Translation/Enabled",gizmoOptions_.translation_snap);
    settings.setValue("Viewport/Snap/Translation/Step",gizmoOptions_.translation_step);
    settings.setValue("Viewport/Snap/Rotation/Enabled",gizmoOptions_.rotation_snap);
    settings.setValue("Viewport/Snap/Rotation/Step",gizmoOptions_.rotation_step);
    settings.setValue("Viewport/Snap/Scale/Enabled",gizmoOptions_.scale_snap);
    settings.setValue("Viewport/Snap/Scale/Step",gizmoOptions_.scale_step);
    const int transformMode=
        findChild<QAction*>("viewportSelectAction") &&
        findChild<QAction*>("viewportSelectAction")->isChecked()?-1:
        findChild<QAction*>("viewportRotateAction") &&
        findChild<QAction*>("viewportRotateAction")->isChecked()?1:
        findChild<QAction*>("viewportScaleAction") &&
        findChild<QAction*>("viewportScaleAction")->isChecked()?2:0;
    settings.setValue("Viewport/TransformTool",transformMode);
    if(!file_.empty())
        settings.setValue(sceneCameraKey(file_)+"/LastCamera",
                          cameraValues(viewport_->camera()));
    settings.setValue("Game/Explore",
                       exploreModeAction_ && exploreModeAction_->isChecked());
    settings.setValue("Game/FPS",
                       fpsModeAction_ && fpsModeAction_->isChecked());
    settings.setValue("Game/PlayerExecutable",configuredPlayerPath_);
}
void QtEditorWindow::closeEvent(QCloseEvent* e) {
    if(!confirmDiscard()){e->ignore();return;}
    if(playerProcess_ && playerProcess_->state()!=QProcess::NotRunning)
        stopGame();
    // Persist the original Editor layout, never an immersive layout in
    // which all dock panes were temporarily hidden.
    if(playSurface_)endPlayOverlay();
    persistWorkspace();QMainWindow::closeEvent(e);
}
} // namespace northstarcpp::editor
