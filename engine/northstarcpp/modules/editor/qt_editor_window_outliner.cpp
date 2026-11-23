#include "qt_editor_window.hpp"
#include "qt_editor_theme.hpp"
#include "editor_visual_prefab.hpp"
#include "qt_place_actors_panel.hpp"
#include <northstarcpp/scene_camera_actor.hpp>
#include "../render/shared/lighting/render_light_components.hpp"
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/player_character_components.hpp>
#include <northstarcpp/player_blueprint.hpp>
#include "qt_player_blueprint_editor.hpp"
#include <northstarcpp/scene_pawn.hpp>
#include <northstarcpp/collision_mesh.hpp>
#include <northstarcpp/collision_hulls.hpp>
#include "qt_collision_cook_task.hpp"
#include "qt_collision_project_settings.hpp"
#include "qt_collision_manage_channels.hpp"
#include <QInputDialog>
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
#include "qt_text_asset_workspace.hpp"
#include "qt_content_drawer.hpp"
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
#include <QWidgetAction>
#include <QTabWidget>
#include <QSplitter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSizePolicy>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QStackedWidget>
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
void QtEditorWindow::setupOutlinerPanel(
    std::function<QMenu*(QWidget*)> const& makePlaceActorMenu) {
    outlinerDock_=new QDockWidget("World Outliner",this);
    outlinerDock_->setObjectName("worldOutlinerDock");
    auto* left=new QWidget(outlinerDock_);
    auto* leftLayout=new QVBoxLayout(left);
    leftLayout->setContentsMargins(0,0,0,0);
    leftLayout->setSpacing(0);
    left->setObjectName("worldOutlinerPanel");
    auto* searchBar=new QWidget(left);
    searchBar->setObjectName("outlinerToolbar");
    auto* searchLayout=new QHBoxLayout(searchBar);
    searchLayout->setContentsMargins(9,8,9,7);
    searchLayout->setSpacing(6);
    outlinerSearch_=new QLineEdit(searchBar);
    outlinerSearch_->setObjectName("outlinerSearch");
    outlinerSearch_->setPlaceholderText("Search actors...");
    outlinerSearch_->setToolTip(
        "Search actor names, layers, assets, and IDs. Use quotes for a phrase, "
        "- to exclude a term, or filters such as type:light and is:hidden.");
    outlinerSearch_->setClearButtonEnabled(true);
    outlinerSearch_->setMinimumHeight(30);
    searchLayout->addWidget(outlinerSearch_,1);
    auto* options=new QToolButton(searchBar);
    options->setObjectName("outlinerViewOptions");
    options->setText("View");
    options->setToolTip("Filter actors and change hierarchy display");
    options->setPopupMode(QToolButton::InstantPopup);
    auto* viewMenu=new QMenu(options);
    options->setMenu(viewMenu);
    searchLayout->addWidget(options);
    auto* filters=viewMenu->addMenu("Search Presets");
    auto addFilter=[this,filters](QString const& label,QString const& query) {
        filters->addAction(label,this,[this,query] {
            outlinerSearch_->setText(query);
            outlinerSearch_->setFocus(Qt::ShortcutFocusReason);
        });
    };
    addFilter("All Actors",{});
    addFilter("Meshes","type:mesh");
    addFilter("Lights","type:light");
    addFilter("Cameras","type:camera");
    addFilter("Pawns","type:pawn");
    addFilter("Startup Pawn","is:startup");
    addFilter("Hidden Actors","is:hidden");
    auto* savedSearches=viewMenu->addMenu("Saved Searches");
    savedSearches->setObjectName("outlinerSavedSearches");
    auto* saveSearch=viewMenu->addAction("Save Current Search...",this,[this] {
        auto const query=outlinerSearch_->text().trimmed();
        if(query.isEmpty())return;
        bool accepted=false;
        auto const name=QInputDialog::getText(this,"Save Outliner Search",
            "Search name",QLineEdit::Normal,{},&accepted).trimmed();
        if(!accepted || name.isEmpty())return;
        auto settings=editorSettings();
        auto searches=settings.value("Outliner/SavedSearches").toMap();
        if(searches.contains(name) && searches.value(name).toString()!=query &&
           QMessageBox::question(this,"Replace Saved Search",
               "Replace the saved search \""+name+"\"?",
               QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)
            return;
        searches.insert(name,query);
        settings.setValue("Outliner/SavedSearches",searches);
        statusBar()->showMessage("Saved Outliner search: "+name,3500);
    });
    saveSearch->setObjectName("outlinerSaveCurrentSearch");
    saveSearch->setEnabled(false);
    connect(outlinerSearch_,&QLineEdit::textChanged,saveSearch,[saveSearch](QString const& text) {
        saveSearch->setEnabled(!text.trimmed().isEmpty());
    });
    connect(savedSearches,&QMenu::aboutToShow,this,[this,savedSearches] {
        savedSearches->clear();
        auto settings=editorSettings();
        auto const searches=settings.value("Outliner/SavedSearches").toMap();
        if(searches.isEmpty()) {
            savedSearches->addAction("No Saved Searches")->setEnabled(false);
            return;
        }
        for(auto it=searches.cbegin();it!=searches.cend();++it) {
            auto const query=it.value().toString();
            auto label=it.key();
            label.replace("&","&&");
            savedSearches->addAction(label,this,[this,query] {
                outlinerSearch_->setText(query);
                outlinerSearch_->setFocus(Qt::ShortcutFocusReason);
            })->setToolTip(query);
        }
        savedSearches->addSeparator();
        savedSearches->addAction("Remove Saved Search...",this,[this] {
            auto settings=editorSettings();
            auto searches=settings.value("Outliner/SavedSearches").toMap();
            bool accepted=false;
            auto const name=QInputDialog::getItem(this,"Remove Outliner Search",
                "Saved search",searches.keys(),0,false,&accepted);
            if(!accepted || !searches.remove(name))return;
            settings.setValue("Outliner/SavedSearches",searches);
        });
    });
    viewMenu->addSeparator();
    auto* expand=viewMenu->addAction("Expand Hierarchy");
    expand->setObjectName("outlinerExpand");
    auto* collapse=viewMenu->addAction("Collapse Hierarchy");
    collapse->setObjectName("outlinerCollapse");
    auto* sort=viewMenu->addAction("Sort Actors by Name");
    sort->setObjectName("outlinerSort");
    sort->setCheckable(true);
    sort->setChecked(true);
    outlinerFollowViewport_=viewMenu->addAction("Follow Viewport Selection");
    outlinerFollowViewport_->setObjectName("outlinerFollowViewportSelection");
    outlinerFollowViewport_->setCheckable(true);
    auto outlinerSettings=editorSettings();
    outlinerFollowViewport_->setChecked(
        outlinerSettings.value("Outliner/FollowViewportSelection",true).toBool());
    connect(outlinerFollowViewport_,&QAction::toggled,this,[](bool enabled) {
        auto settings=editorSettings();
        settings.setValue("Outliner/FollowViewportSelection",enabled);
    });
    viewMenu->addSeparator();
    auto* cefToggle=viewMenu->addAction("Chromium Outliner Preview");
    cefToggle->setObjectName("outlinerCefToggle");
    cefToggle->setCheckable(true);
    auto* addButton=new QToolButton(searchBar);
    addButton->setObjectName("outlinerAdd");
    addButton->setText("Add");
    addButton->setToolTip("Add actor to the scene");
    // Same category/search/action contract as the main toolbar.
    addButton->setMenu(makePlaceActorMenu(addButton));
    addButton->setPopupMode(QToolButton::InstantPopup);
    searchLayout->addWidget(addButton);
    leftLayout->addWidget(searchBar);
    outliner_=new ActorTreeWidget(left);
    outliner_->setObjectName("actorTree");
    outliner_->setHeaderHidden(true);
    outliner_->setColumnCount(2); // Actor label + narrow eye, never a Type column.
    outliner_->setAlternatingRowColors(false);
    outliner_->setMouseTracking(true);
    outliner_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    outliner_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    outliner_->setRootIsDecorated(true);
    outliner_->setIndentation(17);
    outliner_->setIconSize(QSize(16,16));
    outliner_->setAllColumnsShowFocus(false);
    outliner_->setAutoScroll(true);
    outliner_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outliner_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    outliner_->setContextMenuPolicy(Qt::CustomContextMenu);
    outliner_->setUniformRowHeights(true);
    outliner_->setDragEnabled(true);
    outliner_->setAcceptDrops(true);
    outliner_->setDropIndicatorShown(true);
    outliner_->setDragDropMode(QAbstractItemView::InternalMove);
    outliner_->setDefaultDropAction(Qt::MoveAction);
    static_cast<ActorTreeWidget*>(outliner_)->moveActor=
        [this](int actorIndex,int targetIndex,QString targetLayer) {
        if(actorIndex<0 || std::size_t(actorIndex)>=scene_.objects.size())
            return;
        if(targetIndex>=0 && std::size_t(targetIndex)>=scene_.objects.size())
            return;
        if(actorIndex==targetIndex)return;
        auto targetId=targetIndex>=0?
            scene_.objects[std::size_t(targetIndex)].node.id:std::uint64_t{0};
        // Detect cycles using stable IDs, before recording undo history.
        if(targetId) {
            auto selectedId=scene_.objects[std::size_t(actorIndex)].node.id;
            std::unordered_map<std::uint64_t,std::uint64_t> parents;
            parents.reserve(scene_.objects.size());
            for(auto const& object:scene_.objects)
                parents.emplace(object.node.id,object.node.parent);
            for(std::size_t steps=0;targetId && steps<=scene_.objects.size();++steps) {
                if(targetId==selectedId) {
                    log("Cannot attach an actor beneath its descendant.");
                    return;
                }
                auto it=parents.find(targetId);
                if(it==parents.end())break;
                targetId=it->second;
            }
        }
        auto newParent=targetIndex>=0?
            scene_.objects[std::size_t(targetIndex)].node.id:std::uint64_t{0};
        auto newLayer=targetIndex>=0?
            scene_.objects[std::size_t(targetIndex)].node.layer:
            targetLayer.isEmpty()?
                scene_.objects[std::size_t(actorIndex)].node.layer:
                utf8(targetLayer);
        if(scene_.objects[std::size_t(actorIndex)].node.parent==newParent &&
           scene_.objects[std::size_t(actorIndex)].node.layer==newLayer)
            return;
        auto const actorId=scene_.objects[std::size_t(actorIndex)].node.id;
        if(scene_.version<3 || !actorId) {
            editScene([actorIndex,newParent,newLayer](Scene& scene) {
                scene.objects[std::size_t(actorIndex)].node.parent=newParent;
                scene.objects[std::size_t(actorIndex)].node.layer=newLayer;
            },actorIndex);
            return;
        }
        EditorCommandBatch batch;
        batch.expected_revision=scene_api_revision_;
        if(scene_.objects[std::size_t(actorIndex)].node.parent!=newParent) {
            EditorCommand command;
            command.kind=EditorCommandKind::set_parent;
            command.entity_id=actorId;
            command.related_entity_id=newParent;
            batch.operations.push_back(std::move(command));
        }
        if(scene_.objects[std::size_t(actorIndex)].node.layer!=newLayer) {
            EditorCommand command;
            command.kind=EditorCommandKind::set_layer;
            command.entity_id=actorId;
            command.text=newLayer;
            batch.operations.push_back(std::move(command));
        }
        try {
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            service->execute(batch);
        }catch(std::exception const& e) {
            log("Outliner move rejected: "+QString::fromUtf8(e.what()));
        }
    };
    static_cast<ActorTreeWidget*>(outliner_)->toggleVisibility=[this](int index) {
        if(index<0 || std::size_t(index)>=scene_.objects.size())return;
        auto const id=scene_.objects[std::size_t(index)].node.id;
        auto const visible=!scene_.objects[std::size_t(index)].node.visible;
        // Legacy scenes do not guarantee a stable nonzero node ID.
        if(scene_.version<3 || !id) {
            editScene([index,id,visible](Scene& scene) {
                if(std::size_t(index)<scene.objects.size() &&
                   scene.objects[std::size_t(index)].node.id==id)
                    scene.objects[std::size_t(index)].node.visible=visible;
            });
            return;
        }
        try {
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands unavailable");
            EditorCommand command;
            command.kind=EditorCommandKind::set_visibility;
            command.entity_id=id;
            command.flag=visible;
            service->execute({{command},scene_api_revision_});
        }catch(std::exception const& e) {
            log("Outliner visibility rejected: "+QString::fromUtf8(e.what()));
        }
    };
    outliner_->header()->setStretchLastSection(false);
    outliner_->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    outliner_->header()->setSectionResizeMode(1,QHeaderView::Fixed);
    outliner_->header()->resizeSection(1,32);
    connect(sort,&QAction::toggled,this,[this](bool) {
        updateOutliner();
    });
    connect(expand,&QAction::triggered,outliner_,&QTreeWidget::expandAll);
    connect(collapse,&QAction::triggered,outliner_,&QTreeWidget::collapseAll);
    outlinerStack_=new QStackedWidget(left);
    outlinerStack_->setObjectName("worldOutlinerViewStack");
    outlinerStack_->addWidget(outliner_);
    leftLayout->addWidget(outlinerStack_,1);
    connect(cefToggle,&QAction::toggled,this,
            [this,cefToggle](bool enabled) {
        if(!enabled) {
            outlinerStack_->setCurrentWidget(outliner_);
            return;
        }
        try {
            if(!cefOutliner_) {
                auto* view=new NativeUIPreview(outlinerStack_);
                if(!view->supportsHtmlCss()) {
                    delete view;
                    throw std::runtime_error(
                        "CEF HTML provider must be selected in engine.ui");
                }
                view->setObjectName("cefWorldOutliner");
                view->onHtmlAction([this](QString const& action) {
                    if(!action.startsWith("actor:"))return;
                    bool ok=false;
                    auto const id=action.mid(6).toULongLong(&ok);
                    if(!ok)return;
                    auto* item=outlinerItemsById_.value(id,nullptr);
                    if(!item)return;
                    // Existing authoritative scene selection / inspector
                    // handlers are attached to the Qt model. No new editor
                    // commands are implemented by the browser presentation.
                    outliner_->setCurrentItem(item);
                    item->setSelected(true);
                    cefOutlinerValid_=false;
                    updateCefOutliner();
                });
                cefOutliner_=view;
                outlinerStack_->addWidget(view);
            }
            outlinerStack_->setCurrentWidget(cefOutliner_);
            cefOutlinerValid_=false;
            updateCefOutliner();
        } catch(std::exception const& error) {
            outlinerStack_->setCurrentWidget(outliner_);
            QSignalBlocker block(cefToggle);
            cefToggle->setChecked(false);
            statusBar()->showMessage(
                QString("CEF World Outliner: %1").arg(error.what()),10000);
        }
    });
    auto* footer=new QWidget(left);
    footer->setObjectName("outlinerFooter");
    auto* footerLayout=new QHBoxLayout(footer);
    footerLayout->setContentsMargins(0,0,5,0);
    footerLayout->setSpacing(2);
    auto* count=new QLabel("0 actors",footer);
    count->setObjectName("outlinerCount");
    count->setProperty("sceneSummary",count->text());
    count->setMinimumHeight(25);
    count->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    count->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);
    footerLayout->addWidget(count,1);
    outlinerLocateSelection_=new QToolButton(footer);
    outlinerLocateSelection_->setObjectName("outlinerLocateSelection");
    outlinerLocateSelection_->setAccessibleName("Locate selected actor in Outliner");
    outlinerLocateSelection_->hide();
    footerLayout->addWidget(outlinerLocateSelection_);
    connect(outlinerLocateSelection_,&QToolButton::clicked,this,
            &QtEditorWindow::revealOutlinerSelection);
    leftLayout->addWidget(footer);
    outlinerDock_->setWidget(left);
    addDockWidget(Qt::LeftDockWidgetArea,outlinerDock_);
    placeActorsDock_=new QDockWidget("Place Actors",this);
    placeActorsDock_->setObjectName("placeActorsDock");
    placeActorsDock_->setFeatures(QDockWidget::DockWidgetClosable|
                                  QDockWidget::DockWidgetMovable);
    placeActorsDock_->setAllowedAreas(Qt::LeftDockWidgetArea|
                                      Qt::RightDockWidgetArea);
    placeActors_=new QtPlaceActorsPanel(placeActorsDock_);
    placeActors_->placeRequested=[this](QString const& id) {
        placeActorById(id,{0,0,0});
    };
    placeActorsDock_->setWidget(placeActors_);
    addDockWidget(Qt::LeftDockWidgetArea,placeActorsDock_);
    tabifyDockWidget(outlinerDock_,placeActorsDock_);
    outlinerDock_->raise();
    placeActorsDock_->hide();
    connect(placeActorsDock_->toggleViewAction(),&QAction::triggered,
            this,[this](bool showing) {
        if(showing && placeActors_)placeActors_->refreshCatalog();
    });


}

void QtEditorWindow::updateOutlinerSelectionControls() {
    auto* count=outlinerDock_?outlinerDock_->findChild<QLabel*>("outlinerCount"):nullptr;
    if(!count)return;
    QString summary=count->property("sceneSummary").toString();
    if(!selectedActorIds_.empty())
        summary+=QString(" · %1 selected").arg(selectedActorIds_.size());
    count->setText(summary);
    count->setToolTip(summary);
    bool const hasActor=selection_>=0 && std::size_t(selection_)<scene_.objects.size();
    outlinerLocateSelection_->setVisible(hasActor);
    if(!hasActor)return;
    bool const filteredOut=!outlinerItemsById_.contains(
        quint64(scene_.objects[std::size_t(selection_)].node.id));
    outlinerLocateSelection_->setText(filteredOut?"Reveal":"Locate");
    outlinerLocateSelection_->setToolTip(filteredOut?
        "Clear the search to reveal the selected actor":
        "Scroll to the selected actor");
}

void QtEditorWindow::revealOutlinerSelection() {
    if(selection_<0 || std::size_t(selection_)>=scene_.objects.size())return;
    auto const id=scene_.objects[std::size_t(selection_)].node.id;
    if(!outlinerItemsById_.contains(quint64(id)))outlinerSearch_->clear();
    chooseObject(selection_,true);
}

// Chromium is presentation-only. This view reads the existing Qt Outliner,
// which itself was populated from the editor scene API. No second actor cache.
void QtEditorWindow::updateCefOutliner() {
    if(!cefOutliner_||!outliner_||!outlinerStack_||
       outlinerStack_->currentWidget()!=cefOutliner_||
       !outlinerContentValid_)return;
    std::uint64_t signature=outlinerContentHash_;
    signature^=std::uint64_t(selection_+1)*0x9e3779b97f4a7c15ull;
    for(auto id:selectedActorIds_)
        signature^=(id+0x9e3779b97f4a7c15ull)*
                   0xbf58476d1ce4e5b9ull;
    if(cefOutlinerValid_&&signature==cefOutlinerSignature_)return;
    QString html;
    html.reserve(32768);
    html+=QStringLiteral(
        "<main class='ns-outliner'>"
        "<header class='ns-header'><strong>WORLD OUTLINER</strong>"
        "<span>CHROMIUM / engine.ui</span></header>"
        "<section class='ns-rows'>");
    std::size_t visible=0,displayed=0;
    constexpr std::size_t limit=256;
    QTreeWidgetItemIterator iterator(outliner_);
    while(*iterator) {
        auto* item=*iterator++;
        if(item->isHidden())continue;
        int depth=0;
        bool collapsed=false;
        for(auto* parent=item->parent();parent;parent=parent->parent()) {
            ++depth;
            if(!parent->isExpanded())collapsed=true;
        }
        if(collapsed)continue;
        ++visible;
        if(displayed++>=limit)continue;
        auto const index=item->data(0,Qt::UserRole).toInt();
        auto const safe=item->text(0).toHtmlEscaped();
        auto const indent=std::min(9,depth)*12;
        if(index<0) {
            html+=QString("<div class='ns-layer' style='padding-left:%1px'>"
                          "%2</div>").arg(12+indent).arg(safe);
        }else {
            auto const id=item->data(0,Qt::UserRole+1).toULongLong();
            auto const isSelected=item->isSelected();
            html+=QString("<button type='button' class='ns-actor%1' "
                          "data-action='actor:%2' style='padding-left:%3px'>"
                          "<span class='ns-bullet'></span>%4</button>")
                    .arg(isSelected?" selected":"")
                    .arg(id).arg(15+indent).arg(safe);
        }
    }
    html+=QStringLiteral("</section><footer>HTML/CSS · existing scene model · ");
    if(visible>limit)html+=QString("first %1 of %2 visible rows").arg(limit).arg(visible);
    else html+=QString("%1 visible rows").arg(visible);
    html+=QStringLiteral("</footer></main>");
    // CSS is a presentation resource; all model changes and selection actions
    // continue to use the editor's existing scene/command infrastructure.
    static const QString css=QStringLiteral(R"CSS(
        html,body,#northstar-ui,#htmlPanel {margin:0;width:100%;height:100%;}
        .ns-outliner {width:100%;height:100%;display:flex;flex-direction:column;
            background:#151b26;color:#dce7f4;font:12px 'Segoe UI',sans-serif;}
        .ns-outliner * {box-sizing:border-box;}
        .ns-header {display:flex;justify-content:space-between;gap:6px;
            flex-shrink:0;padding:13px 11px;color:#e3ecf7;letter-spacing:1px;
            background:#202b3b;border-bottom:1px solid #39485c;}
        .ns-header span {color:#a1b3c8;font-size:9px;}
        .ns-rows {flex:1;min-height:0;overflow-y:auto;overflow-x:hidden;}
        .ns-layer {height:29px;display:flex;align-items:center;
            font-size:11px;font-weight:700;letter-spacing:.6px;
            color:#a1b3c8;background:#1c2533;border-bottom:1px solid #2a3545;}
        .ns-actor {width:100%;min-height:27px;display:flex;align-items:center;
            text-align:left;gap:7px;color:#d4e0ec;background:transparent;
            border:0;border-bottom:1px solid rgba(80,101,126,.13);
            border-radius:0;font:12px 'Segoe UI',sans-serif;cursor:pointer;}
        .ns-actor:hover {background:#28384d;}
        .ns-actor.selected {background:#294a69;color:#fff;}
        .ns-actor:focus-visible {outline:1px solid #cba851;outline-offset:-1px;}
        .ns-bullet {flex:none;width:6px;height:6px;border-radius:2px;
            background:#72a5d5;}
        footer {padding:9px 11px;flex-shrink:0;border-top:1px solid #334254;
            font-size:10px;color:#a4b5ca;}
    )CSS");
    try {
        cefOutliner_->showHtmlFragment(html,css);
        cefOutlinerSignature_=signature;
        cefOutlinerValid_=true;
    } catch(std::exception const& e) {
        cefOutlinerValid_=false;
        log(QString("CEF Outliner render rejected: %1").arg(e.what()));
    }
}

} // namespace northstarcpp::editor
