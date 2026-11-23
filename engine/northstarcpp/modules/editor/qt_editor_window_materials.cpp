#include "qt_editor_window.hpp"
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
#include <northstarcpp/sky_project_config.hpp>
#include "qt_camera_studio.hpp"
#include "qt_asset_preview_dialog.hpp"
#include "qt_material_asset_dialog.hpp"
#include "qt_prefab_preview.hpp"
#include "editor_prefab.hpp"
#include "qt_material_authoring.hpp"
#include "qt_material_library_edit.hpp"
#include "diagnostics/qt_asset_warnings.hpp"
#include "qt_material_instances.hpp"
#include "qt_material_graph_editor.hpp"
#include "qt_material_gpu_preview.hpp"
#include "qt_material_node_preview_scheduler.hpp"
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QPromise>
#include <QAbstractItemView>
#include <northstarcpp/editor_asset_catalog.hpp>
#include <northstarcpp/scene_component_registry.hpp>
#include <northstarcpp/geometry_scene.hpp>
#include <northstarcpp/provider_inspector.hpp>
#include <northstarcpp/skeletal_animation.hpp>
#include <QClipboard>
#include <QMimeData>
#include <QListWidget>
#include <QUuid>
#include <QAction>
#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QTabBar>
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
namespace {
QImage const& neutralMaterialPreview() {
    static const QImage image=material_authoring::neutral_sphere_preview(96);
    return image;
}
}
void QtEditorWindow::refreshMaterialChoices(bool force) {
    if(!materialPicker_)return;
    QString const root=file_.empty()?QString{}:folderRoot(file_);
    if(!force && cachedMaterialRoot_==root && materialPicker_->count()>0)
        return;
    // Invalidates any in-flight worker result without blocking the UI.
    const bool directoryChanged=cachedMaterialRoot_!=root;
    if(force || directoryChanged) {
        materialSpheres_.clear();
        ++materialPreviewRevision_;
        if(materialPreviewWatcher_)materialPreviewWatcher_->cancel();
    }
    auto previous=materialPicker_->currentData().toString();
    cachedMaterialRoot_=root;
    auto const projectMaterials=file_.empty()?QStringList{}:
        material_authoring::list_materials(native(root));
    auto const sharedRoot=sharedMaterialRoot();
    auto const sharedMaterials=sharedRoot.empty()?QStringList{}:
        material_authoring::list_materials(sharedRoot);
    cachedMaterials_=projectMaterials;
    QSignalBlocker block(materialPicker_);
    materialPicker_->clear();
    materialPicker_->addItem("None",QString{});
    static const QIcon placeholder(QPixmap::fromImage(neutralMaterialPreview()));
    auto addOption=[this](QString const& name,QString const& source) {
        auto const loaded=materialSpheres_.value(name);
        materialPicker_->addItem(loaded.isNull()?placeholder:
            QIcon(QPixmap::fromImage(loaded)),source+" · "+name,name);
        materialPicker_->setItemData(materialPicker_->count()-1,
            source+" material: "+name+"\nStudio sphere shows texture and PBR settings",
            Qt::ToolTipRole);
    };
    QSet<QString> projectOverrides;
    projectOverrides.reserve(projectMaterials.size());
    for(auto const& name:projectMaterials) {
        projectOverrides.insert(name);
        addOption(name,"[Project]");
    }
    for(auto const& name:sharedMaterials) {
        if(projectOverrides.contains(name))continue; // VFS project override
        cachedMaterials_.push_back(name);
        addOption(name,"[Shared]");
    }
    auto const matched=materialPicker_->findData(previous);
    materialPicker_->setCurrentIndex(std::max(0,matched));
    queueMaterialPreviews(matched>0?matched:1);
}
void QtEditorWindow::queueMaterialPreviews(int nearIndex) {
    if(!materialPicker_ || file_.empty() || cachedMaterials_.empty())
        return;
    materialPreviewFocus_=std::clamp(nearIndex,1,
        std::max(1,materialPicker_->count()-1));
    if(materialPreviewWatcher_)return;
    // Async, bounded demand batches. No material parsing or texture decode
    // occurs on the GUI thread when the dropdown is opened or searched.
    QStringList work;
    QHash<QString,int> pickerIndex;
    auto add=[&](int index) {
        if(index<1 || index>=materialPicker_->count())return;
        auto const ref=materialPicker_->itemData(index).toString();
        if(!ref.isEmpty() && !materialSpheres_.contains(ref) &&
           !pickerIndex.contains(ref)) {
            pickerIndex.insert(ref,index);
            work.push_back(ref);
        }
    };
    add(materialPreviewFocus_);
    for(int d=1;d<=10;++d) {
        add(materialPreviewFocus_+d);
        add(materialPreviewFocus_-d);
    }
    // Populate the first screen even if no item was highlighted yet.
    if(work.size()<12)
        for(int i=1;i<materialPicker_->count() && i<=20;++i)add(i);
    if(work.isEmpty())return;
    auto const focus=materialPreviewFocus_;
    auto const revision=materialPreviewRevision_;
    auto const root=native(cachedMaterialRoot_);
    auto const shared=sharedMaterialRoot();
    using Preview=QPair<QString,QImage>;
    auto* watcher=new QFutureWatcher<Preview>(this);
    materialPreviewWatcher_=watcher;
    connect(watcher,&QFutureWatcher<Preview>::resultReadyAt,this,
            [this,watcher,revision,pickerIndex](int resultIndex) {
        if(revision!=materialPreviewRevision_)return;
        auto const result=watcher->resultAt(resultIndex);
        auto const& ref=result.first;
        auto const& preview=result.second;
        auto const& image=preview.isNull()?neutralMaterialPreview():preview;
        materialSpheres_.insert(ref,image);
        auto const index=pickerIndex.value(ref);
        QSignalBlocker block(materialPicker_);
        materialPicker_->setItemIcon(index,QIcon(QPixmap::fromImage(image)));
    });
    connect(watcher,&QFutureWatcher<Preview>::finished,this,
            [this,watcher,revision,focus] {
        watcher->deleteLater();
        materialPreviewWatcher_=nullptr;
        if(revision!=materialPreviewRevision_ || materialPreviewFocus_!=focus)
            queueMaterialPreviews(materialPreviewFocus_);
    });
    watcher->setFuture(QtConcurrent::run([root,shared,work](QPromise<Preview>& previews) {
        // Decode sequentially and publish each preview as soon as it is ready.
        for(auto const& ref:work) {
            if(previews.isCanceled())break;
            auto const& source=availableMaterial(root,ref)?root:shared;
            previews.addResult(qMakePair(ref,source.empty()?QImage{}:
                material_authoring::sphere_preview(source,ref,96)));
        }
    }));
}
void QtEditorWindow::assignMaterial(int actor,QString const& reference) {
    if(actor<0 || std::size_t(actor)>=scene_.objects.size())return;
    if(!reference.isEmpty()) {
        if(!material_authoring::is_material(reference)) {
            log("Only materials may be assigned to scene objects");return;
        }
        auto const project=native(folderRoot(file_));
        if(!availableMaterial(project,reference) &&
           !availableMaterial(sharedMaterialRoot(),reference)) {
            log("Material not found in project content or sharedAssets: "+reference);
            return;
        }
    }
    try {
        auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
            "engine.editor.commands",api::ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Commands provider unavailable");
        EditorCommand command;
        command.kind=EditorCommandKind::assign_material;
        command.entity_id=scene_.objects[std::size_t(actor)].node.id;
        command.text=utf8(reference);
        service->execute({{std::move(command)},0});
    }catch(std::exception const& e) {
        log("Material assignment rejected: "+from8(e.what()));
        return;
    }
    if(!reference.isEmpty())
        log("Assigned material "+reference+" to actor "+
            from8(scene_.objects[std::size_t(actor)].name));
}
void QtEditorWindow::handleAssetDrop(
    QString const& reference,QVector3D position,int hitActor) {
    if(!safe_virtual_path(utf8(reference))) {
        log("Asset drop rejected: unsafe virtual path");return;
    }
    if(material_authoring::is_texture(reference)) {
        if(hitActor<0 || std::size_t(hitActor)>=scene_.objects.size()) {
            statusBar()->showMessage(
                "Drop a texture onto an object to create and assign a material",5000);
            return;
        }
        if(file_.empty()) {
            log("Save the scene into a project before creating a material");return;
        }
        try {
            auto const created=material_authoring::make_material_for_texture(
                native(folderRoot(file_)),reference);
            browser_->refresh();
            refreshMaterialChoices(true);
            assignMaterial(hitActor,created);
            statusBar()->showMessage(
                "Created "+created+" (Base Color: "+reference+")",6500);
        }catch(std::exception const& e) {
            log("Texture-to-material conversion failed: "+from8(e.what()));
        }
    } else if(material_authoring::is_material(reference)) {
        if(hitActor<0 || std::size_t(hitActor)>=scene_.objects.size()) {
            statusBar()->showMessage("Drop a material onto an existing actor",5000);
            return;
        }
        assignMaterial(hitActor,reference);
    } else if(reference.endsWith(".nprefab",Qt::CaseInsensitive)) {
        instantiatePrefab(reference,position);
    } else if(isMesh(reference)) {
        // Surface coordinates are supplied by the engine.collision narrowphase.
        createActor(reference,position);
    } else {
        statusBar()->showMessage(
            "Drop a prefab or mesh to place it, or a material/texture onto an actor",5000);
    }
}
void QtEditorWindow::openMaterialEditor(QString const& reference) {
    if(file_.empty() || reference.isEmpty())return;
    if(material_authoring::is_material_instance(reference)) {
        try {
            auto const root=native(folderRoot(file_));
            if(!availableMaterial(root,reference)) {
                QMessageBox::information(this,"Material Instance",
                    "Shared Material Instances are read-only. Create a project-local instance.");
                return;
            }
            if(material_authoring::edit_material_instance_dialog(
                this,root,reference)) {
                browser_->refresh();
                viewport_->setAssetSources(project_sky::find_root(file_),file_);
                refreshMaterialChoices(true);
                updateInspector();
                viewport_->update();
                log("Saved GPU Material Instance: "+reference);
            }
        }catch(std::exception const& e) {
            QMessageBox::warning(this,"Material Instance",from8(e.what()));
        }
        return;
    }
    if(reference.contains(".ymat@",Qt::CaseInsensitive)) {
        // The Material Editor operates on a selected NEF8 material entry.
        // A library itself remains a browsable Content Browser directory.
        try {
            auto const root=native(folderRoot(file_));
            auto const library=reference.left(reference.indexOf('@'));
            auto const local=root/std::filesystem::u8path(utf8(library));
            auto const shared=sharedMaterialRoot();
            auto const base=std::filesystem::is_regular_file(local)?root:shared;
            auto transactions=base==root?
                engine_api_registry_->resolve<IEditorAssetTransactionsApi>(
                    "engine.editor.assets",api::ApiContext::editor):nullptr;
            (void)openMaterialAssetDialog(this,base,utf8(reference),transactions);
            browser_->refresh();
            viewport_->setAssetSources(project_sky::find_root(file_),file_);
            refreshMaterialChoices(true);
            updateInspector();
            viewport_->update();
        }catch(std::exception const& e) {
            QMessageBox::warning(this,"Material Editor",from8(e.what()));
        }
        return;
    }
    if(!reference.endsWith(".ymat",Qt::CaseInsensitive)) {
        openAssetPreviewModal(this,native(folderRoot(file_)),
            utf8(reference),AssetKind::material);
        return;
    }
    namespace ma=material_authoring;
    try {
        auto const root=native(folderRoot(file_));
        if(!availableMaterial(root,reference)) {
            openAssetPreviewModal(this,sharedMaterialRoot(),
                                  utf8(reference),AssetKind::material);
            return;
        }
        QJsonObject original;
        try {
            original=ma::load_descriptor(root,reference);
        }catch(std::exception const&) {
            if(!reference.endsWith(".ymat",Qt::CaseInsensitive))throw;
            // Imported YMAT kind-4 or multi-entry kind-30 libraries have no
            // editable single-material editor payload: inspect safely, do not
            // overwrite their binary library with a synthetic descriptor.
            openAssetPreviewModal(this,root,utf8(reference),AssetKind::material);
            return;
        }
        auto assetService=engine_api_registry_->resolve<IEditorAssetTransactionsApi>(
            "engine.editor.assets",api::ApiContext::editor);
        if(!assetService)
            throw std::runtime_error("Asset Transactions API unavailable");
        auto opened=assetService->read(utf8(reference));
        QDialog dialog(this);
        dialog.setObjectName("northstarMaterialEditor");
        dialog.setWindowTitle("Material Editor — "+reference);
        // Responsive Unreal-style editor: respect available desktop size.
        dialog.setWindowFlag(Qt::WindowMaximizeButtonHint,true);
        dialog.setSizeGripEnabled(true);
        dialog.setMinimumSize(860,590);
        if(auto const* screen=QGuiApplication::primaryScreen()) {
            auto const available=screen->availableGeometry();
            dialog.resize(std::min(1160,std::max(860,available.width()-90)),
                          std::min(730,std::max(590,available.height()-85)));
        }else dialog.resize(1160,730);
        auto* layout=new QVBoxLayout(&dialog);
        auto* tabs=new QTabWidget(&dialog);
        tabs->setObjectName("materialEditorTabs");
        auto* visualWorkspace=new QWidget(tabs);
        auto* visualLayout=new QVBoxLayout(visualWorkspace);
        visualLayout->setContentsMargins(0,0,0,0);
        auto* mainSplit=new QSplitter(Qt::Horizontal,visualWorkspace);
        mainSplit->setObjectName("materialEditorMainSplitter");
        mainSplit->setChildrenCollapsible(true);
        mainSplit->setHandleWidth(7);
        auto* leftSplit=new QSplitter(Qt::Vertical,mainSplit);
        leftSplit->setObjectName("materialEditorPreviewSplitter");
        leftSplit->setChildrenCollapsible(true);
        leftSplit->setHandleWidth(7);
        auto* properties=new QWidget(leftSplit);
        auto* surfaceScroll=new QScrollArea(leftSplit);
        surfaceScroll->setObjectName("materialEditorSurfaceScroll");
        surfaceScroll->setWidgetResizable(true);
        surfaceScroll->setFrameShape(QFrame::NoFrame);
        surfaceScroll->setWidget(properties);
        auto* surfaceLayout=new QVBoxLayout(properties);
        auto* graphEditor=new MaterialGraphEditor(
            original.value("graph").toObject(),mainSplit,root);
        auto* gpuPreview=new MaterialGpuPreview(root,leftSplit);
        gpuPreview->setObjectName("materialEditorLiveGpuPreview");
        properties->setObjectName("materialEditorSurfaceProperties");
        leftSplit->addWidget(gpuPreview);
        leftSplit->addWidget(surfaceScroll);
        leftSplit->setStretchFactor(0,3);
        leftSplit->setStretchFactor(1,2);
        leftSplit->setSizes({340,260});
        mainSplit->addWidget(leftSplit);
        mainSplit->addWidget(graphEditor);
        mainSplit->setStretchFactor(0,2);
        mainSplit->setStretchFactor(1,5);
        mainSplit->setSizes({335,900});
        // Small UE-style workspace controls. Each dock remains an ordinary
        // Qt widget, so graph/material state never depends on panel layout.
        auto* dockToolbar=new QWidget(visualWorkspace);
        dockToolbar->setObjectName("materialEditorDockToolbar");
        auto* dockControls=new QHBoxLayout(dockToolbar);
        dockControls->setContentsMargins(8,3,8,3);
        dockControls->setSpacing(6);
        auto* dockTitle=new QLabel("MATERIAL EDITOR",dockToolbar);
        dockTitle->setStyleSheet(
            "font-weight:700;letter-spacing:1px;color:#9fb7c8");
        dockControls->addWidget(dockTitle);
        dockControls->addStretch();
        auto* showPreview=new QToolButton(dockToolbar);
        showPreview->setObjectName("materialEditorTogglePreview");
        showPreview->setText("Preview & Properties");
        showPreview->setToolTip("Show or hide the left Preview / Surface Details dock");
        showPreview->setCheckable(true);
        showPreview->setChecked(true);
        dockControls->addWidget(showPreview);
        auto* showInspector=new QToolButton(dockToolbar);
        showInspector->setObjectName("materialEditorToggleInspector");
        showInspector->setText("Node Inspector");
        showInspector->setToolTip("Show or hide the Palette / Node Details dock");
        showInspector->setCheckable(true);
        showInspector->setChecked(true);
        dockControls->addWidget(showInspector);
        auto* focusGraph=new QToolButton(dockToolbar);
        focusGraph->setObjectName("materialEditorFocusGraph");
        focusGraph->setText("Graph Only");
        focusGraph->setToolTip("Give all available space to the material graph");
        dockControls->addWidget(focusGraph);
        auto* bakeGpuNodes=new QToolButton(dockToolbar);
        bakeGpuNodes->setObjectName("materialEditorBakeGpuNodes");
        bakeGpuNodes->setText("Bake GPU Nodes");
        bakeGpuNodes->setToolTip(
            "Computable nodes are rendered automatically by an independent "
            "native engine.render context. This button refreshes the LRU "
            "cache or cancels a running queue. Neither YMAT nor the main "
            "lit Preview is modified.");
        dockControls->addWidget(bakeGpuNodes);
        auto* nodeGpuStatus=new QLabel(dockToolbar);
        nodeGpuStatus->setObjectName("materialEditorNodeGpuStatus");
        nodeGpuStatus->setText({});
        nodeGpuStatus->setStyleSheet("color:#90b7c8;font-size:10px");
        dockControls->addWidget(nodeGpuStatus);
        auto* resetLayout=new QToolButton(dockToolbar);
        resetLayout->setObjectName("materialEditorResetLayout");
        resetLayout->setText("Reset Layout");
        resetLayout->setToolTip("Restore compact default panel sizes");
        dockControls->addWidget(resetLayout);
        auto* nodeInspector=graphEditor->findChild<QWidget*>(
            "materialGraphRightSidebar");
        auto* graphSplit=graphEditor->findChild<QSplitter*>(
            "materialGraphWorkspace");
        auto* inspectorTabs=graphEditor->findChild<QTabWidget*>(
            "materialGraphInspectorTabs");
        if(!nodeInspector || !graphSplit || !inspectorTabs)
            throw std::runtime_error("Material Editor node inspector layout missing");
        connect(showPreview,&QToolButton::toggled,leftSplit,&QWidget::setVisible);
        connect(showInspector,&QToolButton::toggled,
                nodeInspector,&QWidget::setVisible);
        connect(focusGraph,&QToolButton::clicked,&dialog,
                [showPreview,showInspector] {
            showPreview->setChecked(false);
            showInspector->setChecked(false);
        });
        connect(resetLayout,&QToolButton::clicked,&dialog,
                [showPreview,showInspector,mainSplit,leftSplit,
                 graphSplit,inspectorTabs] {
            showPreview->setChecked(true);
            showInspector->setChecked(true);
            mainSplit->setSizes({335,850});
            leftSplit->setSizes({340,260});
            graphSplit->setSizes({750,260});
            inspectorTabs->setCurrentIndex(0);
        });
        visualLayout->addWidget(dockToolbar);
        visualLayout->addWidget(mainSplit,1);
        tabs->addTab(visualWorkspace,"Material Graph");
        // Properties are docked below the sphere in the visual workspace.
        // Graph and node inspector remain visible beside the preview.
        layout->addWidget(tabs,1);
        // Material Editor has its own workspace; do not reset preferred
        // panel widths and active tab every time an asset is opened.
        QSettings workspace("KaylasSystems","NorthStarQtEditor");
        // The old 1440x900 layout had incompatible panel constraints.
        // Migrate once to a compact initial layout, then retain user changes.
        if(workspace.value("MaterialEditor/LayoutVersion",0).toInt()==2) {
            dialog.restoreGeometry(workspace.value(
                "MaterialEditor/WindowGeometry").toByteArray());
            auto const mainState=workspace.value(
                "MaterialEditor/MainSplitterState").toByteArray();
            if(!mainState.isEmpty())mainSplit->restoreState(mainState);
            auto const previewState=workspace.value(
                "MaterialEditor/PreviewSplitterState").toByteArray();
            if(!previewState.isEmpty())leftSplit->restoreState(previewState);
            auto const graphState=workspace.value(
                "MaterialEditor/GraphSplitterState").toByteArray();
            if(!graphState.isEmpty())graphSplit->restoreState(graphState);
            inspectorTabs->setCurrentIndex(std::clamp(
                workspace.value("MaterialEditor/InspectorTab",0).toInt(),0,1));
            showPreview->setChecked(workspace.value(
                "MaterialEditor/ShowPreview",true).toBool());
            showInspector->setChecked(workspace.value(
                "MaterialEditor/ShowInspector",true).toBool());
        }
        tabs->setCurrentIndex(0);
        connect(&dialog,&QDialog::finished,&dialog,
                [&dialog,mainSplit,leftSplit,graphSplit,inspectorTabs,
                 showPreview,showInspector](int) {
            QSettings state("KaylasSystems","NorthStarQtEditor");
            state.setValue("MaterialEditor/LayoutVersion",2);
            state.setValue("MaterialEditor/WindowGeometry",dialog.saveGeometry());
            state.setValue("MaterialEditor/MainSplitterState",mainSplit->saveState());
            state.setValue("MaterialEditor/PreviewSplitterState",leftSplit->saveState());
            state.setValue("MaterialEditor/GraphSplitterState",graphSplit->saveState());
            state.setValue("MaterialEditor/InspectorTab",
                           inspectorTabs->currentIndex());
            state.setValue("MaterialEditor/ShowPreview",showPreview->isChecked());
            state.setValue("MaterialEditor/ShowInspector",
                           showInspector->isChecked());
        });
        auto* form=new QFormLayout;
        auto* title=new QLineEdit(original.value("name").toString(),&dialog);
        title->setObjectName("materialName");
        title->setReadOnly(true);
        form->addRow("Material",title);
        auto* shader=new QComboBox(&dialog);
        shader->setObjectName("materialShader");
        shader->addItems({"standard_lit","unlit"});
        shader->setCurrentText(original.value("shader").toString());
        form->addRow("Shader",shader);
        auto* albedo=new QWidget(&dialog);
        auto* colorLayout=new QHBoxLayout(albedo);
        colorLayout->setContentsMargins(0,0,0,0);
        auto* color=new QLineEdit(original.value("base_color").toString(),albedo);
        color->setObjectName("materialBaseColor");
        auto* chooseColor=new QPushButton("Choose...",albedo);
        colorLayout->addWidget(color);
        colorLayout->addWidget(chooseColor);
        connect(chooseColor,&QPushButton::clicked,&dialog,[this,color,&dialog] {
            auto const initial=QColor(color->text());
            auto const next=QColorDialog::getColor(initial,&dialog,
                "Choose Material Base Color",QColorDialog::DontUseNativeDialog);
            if(next.isValid())color->setText(next.name());
        });
        form->addRow("Base Color Tint",albedo);
        auto number=[&](char const* key,QString const& title) {
            auto* spin=new QDoubleSpinBox(&dialog);
            spin->setObjectName("material_"+QString::fromUtf8(key));
            spin->setRange(0,1);
            spin->setDecimals(3);
            spin->setSingleStep(.05);
            spin->setValue(original.value(key).toDouble());
            form->addRow(title,spin);
            return spin;
        };
        auto* metallic=number("metallic","Metallic");
        auto* roughness=number("roughness","Roughness");
        auto const textureNames=ma::list_textures(root);
        auto* preview=new QLabel(properties);
        preview->setObjectName("materialTexturePreview");
        preview->setFixedSize(112,104);
        preview->setAlignment(Qt::AlignCenter);
        preview->setWordWrap(true);
        preview->setStyleSheet(
            "background:#171e26;border:1px solid #4a6276;border-radius:4px;"
            "color:#a8bbc8;font-size:11px");
        auto* textureInfo=new QLabel(properties);
        textureInfo->setObjectName("materialBaseColorTextureInfo");
        textureInfo->setWordWrap(true);
        textureInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
        textureInfo->setText("No Base Color texture");
        QPushButton* pasteBaseTexture=nullptr;
        QPushButton* browseBaseTexture=nullptr;
        QPushButton* clearBaseTexture=nullptr;
        struct TextureField{char const* key;QComboBox* widget;};
        std::vector<TextureField> textureFields;
        for(auto const& [key,label]:std::initializer_list<std::pair<char const*,char const*>>{
            {"base_color_texture","Base Color Texture"},
            {"normal_texture","Normal Texture"},
            {"roughness_texture","Roughness Texture"},
            {"metallic_texture","Metallic Texture"},
            {"emissive_texture","Emissive Texture"}}) {
            auto* picker=new QComboBox(&dialog);
            picker->setObjectName(QString("materialSlot_")+key);
            picker->addItem("None",QString{});
            for(auto const& name:textureNames)
                picker->addItem(name,name);
            auto const current=original.value(key).toString();
            int selected=picker->findData(current);
            if(selected<0 && !current.isEmpty()) {
                picker->addItem("Missing: "+current,current);
                selected=picker->count()-1;
            }
            picker->setCurrentIndex(std::max(selected,0));
            picker->setSizeAdjustPolicy(
                QComboBox::AdjustToMinimumContentsLengthWithIcon);
            if(QString::fromLatin1(key)=="base_color_texture") {
                auto* panel=new QWidget(properties);
                panel->setObjectName("materialBaseColorTextureSlot");
                auto* column=new QVBoxLayout(panel);
                column->setContentsMargins(0,0,0,0);
                column->setSpacing(4);
                column->addWidget(picker);
                auto* actions=new QHBoxLayout;
                actions->setSpacing(4);
                browseBaseTexture=new QPushButton("Find...",panel);
                browseBaseTexture->setObjectName("materialBaseColorTextureBrowse");
                pasteBaseTexture=new QPushButton("Paste",panel);
                pasteBaseTexture->setObjectName("materialBaseColorTexturePaste");
                clearBaseTexture=new QPushButton("Clear",panel);
                clearBaseTexture->setObjectName("materialBaseColorTextureClear");
                actions->addWidget(browseBaseTexture);
                actions->addWidget(pasteBaseTexture);
                actions->addWidget(clearBaseTexture);
                column->addLayout(actions);
                auto* thumbnail=new QHBoxLayout;
                thumbnail->addWidget(preview);
                thumbnail->addWidget(textureInfo,1);
                column->addLayout(thumbnail);
                form->addRow("Base Color Texture",panel);
            }else form->addRow(label,picker);
            textureFields.push_back({key,picker});
        }
        surfaceLayout->addLayout(form);
        auto* textureWarnings=new AssetWarningPanel(properties);
        textureWarnings->setMaximumHeight(155);
        surfaceLayout->addWidget(textureWarnings);
        auto updatePreview=[root,preview,textureInfo,textureWarnings,
                            base=textureFields.front().widget] {
            auto const source=base->currentData().toString();
            preview->setToolTip(source);
            if(source.isEmpty()) {
                textureWarnings->setWarnings({});
                preview->setPixmap(QPixmap{});
                preview->setText("No texture");
                textureInfo->setText("None\nUse Find or Paste");
                return;
            }
            try {
                // Decode the actual project resource, including YTD textures.
                auto const image=ma::preview_texture_reference(root,source,256);
                if(image.isNull()) {
                    preview->setPixmap(QPixmap{});
                    preview->setText("GPU texture");
                    textureInfo->setText(source+"\nPreview unavailable");
                    textureWarnings->setWarnings({
                        {AssetWarningKind::Other,source,
                         "No CPU thumbnail. The native GPU preview may "
                         "still resolve this texture; verify its VFS binding."}});
                }else {
                    textureWarnings->setWarnings({});
                    preview->setText({});
                    preview->setPixmap(QPixmap::fromImage(image.scaled(
                        preview->size()-QSize(8,8),Qt::KeepAspectRatio,
                        Qt::SmoothTransformation)));
                    textureInfo->setText(QString("%1\n%2 × %3")
                        .arg(source).arg(image.width()).arg(image.height()));
                }
            }catch(std::exception const& e) {
                preview->setPixmap(QPixmap{});
                preview->setText("Missing");
                textureInfo->setText(source+"\nInvalid texture");
                textureWarnings->setWarnings({
                    {AssetWarningKind::Texture,source,from8(e.what())}});
            }
        };
        connect(textureFields.front().widget,QOverload<int>::of(&QComboBox::currentIndexChanged),
                &dialog,[updatePreview](int) {updatePreview();});
        updatePreview();
        auto* baseTexture=textureFields.front().widget;
        auto selectBaseTexture=[baseTexture](QString const& ref) {
            int index=baseTexture->findData(ref);
            if(index<0) {
                baseTexture->addItem(ref,ref);
                index=baseTexture->findData(ref);
            }
            baseTexture->setCurrentIndex(index);
        };
        connect(clearBaseTexture,&QPushButton::clicked,&dialog,
                [baseTexture] {baseTexture->setCurrentIndex(0);});
        connect(browseBaseTexture,&QPushButton::clicked,&dialog,
                [&,root,selectBaseTexture] {
            QDialog chooser(&dialog);
            chooser.setWindowTitle("Find Project Texture — Base Color");
            chooser.setObjectName("materialBaseColorTextureChooser");
            chooser.resize(680,460);
            auto* column=new QVBoxLayout(&chooser);
            auto* query=new QLineEdit(&chooser);
            query->setPlaceholderText("Filter project textures by name or path...");
            query->setClearButtonEnabled(true);
            column->addWidget(query);
            auto* assets=new QListWidget(&chooser);
            assets->setObjectName("materialBaseColorTextureResults");
            assets->setUniformItemSizes(true);
            for(auto const& name:textureNames)assets->addItem(name);
            column->addWidget(assets,1);
            auto* thumbnail=new QLabel(&chooser);
            thumbnail->setObjectName("materialBaseColorTextureChoicePreview");
            thumbnail->setFixedHeight(115);
            thumbnail->setAlignment(Qt::AlignCenter);
            thumbnail->setStyleSheet("background:#151e28;color:#a7bdcc");
            column->addWidget(thumbnail);
            auto* actions=new QDialogButtonBox(
                QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&chooser);
            column->addWidget(actions);
            connect(query,&QLineEdit::textChanged,&chooser,
                    [assets](QString const& text) {
                for(int i=0;i<assets->count();++i) {
                    auto* row=assets->item(i);
                    row->setHidden(!row->text().contains(
                        text,Qt::CaseInsensitive));
                }
            });
            connect(assets,&QListWidget::currentTextChanged,&chooser,
                    [root,thumbnail](QString const& ref) {
                try {
                    auto image=ma::preview_texture_reference(root,ref,224);
                    thumbnail->setPixmap(image.isNull()?QPixmap{}:
                        QPixmap::fromImage(image.scaled(
                            220,110,Qt::KeepAspectRatio,
                            Qt::SmoothTransformation)));
                    thumbnail->setText(image.isNull()?
                        "Native GPU texture; CPU thumbnail unavailable":QString{});
                }catch(std::exception const&) {
                    thumbnail->setPixmap(QPixmap{});
                    thumbnail->setText("Texture preview unavailable");
                }
            });
            connect(assets,&QListWidget::itemDoubleClicked,
                    &chooser,[&chooser](QListWidgetItem*){chooser.accept();});
            connect(actions,&QDialogButtonBox::accepted,
                    &chooser,&QDialog::accept);
            connect(actions,&QDialogButtonBox::rejected,
                    &chooser,&QDialog::reject);
            auto const current=baseTexture->currentData().toString();
            auto matches=assets->findItems(current,Qt::MatchExactly);
            if(!matches.isEmpty())assets->setCurrentItem(matches.front());
            if(chooser.exec()!=QDialog::Accepted ||
               !assets->currentItem() ||
               assets->currentItem()->isHidden())return;
            try {
                auto const ref=ma::project_texture_from_clipboard(
                    root,assets->currentItem()->text());
                selectBaseTexture(ref);
            }catch(std::exception const& e) {
                QMessageBox::warning(&dialog,"Invalid texture",from8(e.what()));
            }
        });
        connect(pasteBaseTexture,&QPushButton::clicked,&dialog,
                [&,root,selectBaseTexture] {
            auto const* clipboard=QGuiApplication::clipboard()->mimeData();
            if(!clipboard)return;
            try {
                auto text=clipboard->text().trimmed();
                if(text.isEmpty() && clipboard->hasUrls())
                    for(auto const& url:clipboard->urls())
                        if(url.isLocalFile()) {
                            text=url.toLocalFile();
                            break;
                        }
                if(!text.isEmpty()) {
                    selectBaseTexture(
                        ma::project_texture_from_clipboard(root,text));
                }else if(clipboard->hasImage()) {
                    auto image=qvariant_cast<QImage>(clipboard->imageData());
                    if(image.isNull()||image.width()>8192 ||
                       image.height()>8192 ||
                       qint64(image.width())*image.height()>16000000)
                        throw std::invalid_argument(
                            "Clipboard bitmap is empty or exceeds 16 MP");
                    QDir project(qpath(root));
                    auto const parent=project.filePath("Textures");
                    auto const subfolder=project.filePath("Textures/Clipboard");
                    if(QFileInfo(parent).isSymLink() ||
                       QFileInfo(subfolder).isSymLink())
                        throw std::invalid_argument(
                            "Project texture directory must not be a symlink");
                    if(!project.mkpath("Textures/Clipboard"))
                        throw std::runtime_error(
                            "Cannot create project texture directory");
                    auto const ref="Textures/Clipboard/Pasted_"+
                        QUuid::createUuid().toString(QUuid::WithoutBraces)+
                        ".png";
                    QSaveFile file(project.filePath(ref));
                    if(!file.open(QIODevice::WriteOnly) ||
                       !image.save(&file,"PNG") || !file.commit())
                        throw std::runtime_error(
                            "Failed to import clipboard image into project");
                    selectBaseTexture(
                        ma::project_texture_from_clipboard(root,ref));
                }else {
                    throw std::invalid_argument(
                        "Clipboard does not contain a texture path or image");
                }
            }catch(std::exception const& e) {
                QMessageBox::warning(&dialog,"Base Color Texture",
                    from8(e.what()));
            }
        });
        // All controls feed a throttled, isolated material asset preview.
        // The preview reuses engine.render and never overwrites project assets.
        auto editedDescriptor=[&]() {
            QJsonObject edited=original;
            edited.insert("shader",shader->currentText());
            edited.insert("base_color",color->text().trimmed());
            edited.insert("metallic",metallic->value());
            edited.insert("roughness",roughness->value());
            for(auto const& item:textureFields)
                edited.insert(item.key,item.widget->currentData().toString());
            if(graphEditor->enabled())edited.insert("graph",graphEditor->graph());
            else edited.remove("graph");
            return edited;
        };
        auto updateGpu=[&]() {
            auto descriptor=editedDescriptor();
            graphEditor->setTextureBindings(descriptor);
            if(graphEditor->enabled() &&
               !graphEditor->previewedNodeId().isEmpty()) {
                QString diagnostic;
                auto const isolated=graphEditor->gpuPreviewGraph(&diagnostic);
                if(!diagnostic.isEmpty()) {
                    graphEditor->showDiagnostic(diagnostic);
                    return;
                }
                // Only the scratch GPU preview receives the temporary output.
                // Save continues to use editedDescriptor(), unchanged.
                descriptor["graph"]=isolated;
            }
            gpuPreview->setMaterial(std::move(descriptor));
        };
        // Engine-rendered frames feed a card thumbnail only after GPU draw.
        connect(gpuPreview,&MaterialGpuPreview::gpuFrameRendered,
                &dialog,[graphEditor,gpuPreview] {
            auto const nodeId=graphEditor->previewedNodeId();
            if(nodeId.isEmpty())return;
            auto frame=gpuPreview->captureGpuNodePreview();
            if(!frame.isNull())
                graphEditor->setNodeGpuPreview(nodeId,std::move(frame));
        });
        connect(graphEditor,&MaterialGraphEditor::graphChanged,
                graphEditor,&MaterialGraphEditor::clearNodeGpuPreviews);
        connect(graphEditor,&MaterialGraphEditor::previewNodeChanged,
                &dialog,updateGpu);
        connect(graphEditor,&MaterialGraphEditor::graphChanged,
                &dialog,updateGpu);
        connect(gpuPreview,&MaterialGpuPreview::shaderDiagnostic,
                graphEditor,&MaterialGraphEditor::showDiagnostic);
        // Never rebind the visible PBR Preview while baking expressions.
        // The worker owns an independent native GPU swapchain and scratch YMAT.
        auto* thumbnailGpu=new MaterialGpuPreview(root,&dialog);
        thumbnailGpu->setWindowFlags(Qt::Tool|Qt::FramelessWindowHint|
                                     Qt::WindowDoesNotAcceptFocus);
        thumbnailGpu->setAttribute(Qt::WA_ShowWithoutActivating,true);
        thumbnailGpu->setNodePreviewWorkerMode(true);
        thumbnailGpu->resize(370,500);
        auto* nodeScheduler=new MaterialNodeGpuPreviewScheduler(
            graphEditor,thumbnailGpu,bakeGpuNodes,nodeGpuStatus,
            editedDescriptor,&dialog,true,{},root);
        connect(shader,QOverload<int>::of(&QComboBox::currentIndexChanged),
                nodeScheduler,[nodeScheduler](int){nodeScheduler->requestUpdate();});
        connect(color,&QLineEdit::textChanged,nodeScheduler,
                [nodeScheduler](QString const&){nodeScheduler->requestUpdate();});
        connect(metallic,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                nodeScheduler,[nodeScheduler](double){nodeScheduler->requestUpdate();});
        connect(roughness,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                nodeScheduler,[nodeScheduler](double){nodeScheduler->requestUpdate();});
        for(auto const& item:textureFields)
            connect(item.widget,QOverload<int>::of(&QComboBox::currentIndexChanged),
                    nodeScheduler,[nodeScheduler](int){nodeScheduler->requestUpdate();});
        QTimer::singleShot(0,&dialog,[thumbnailGpu] {
            // A live native HWND is required for D3D12/Vulkan readback.
            // Park it outside the virtual desktop instead of hiding the HWND.
            thumbnailGpu->move(-30000,-30000);
            thumbnailGpu->show();
            thumbnailGpu->move(-30000,-30000);
        });
        connect(shader,QOverload<int>::of(&QComboBox::currentIndexChanged),
                &dialog,[updateGpu](int){updateGpu();});
        connect(color,&QLineEdit::textChanged,&dialog,
                [updateGpu](QString const&){updateGpu();});
        connect(metallic,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                &dialog,[updateGpu](double){updateGpu();});
        connect(roughness,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                &dialog,[updateGpu](double){updateGpu();});
        for(auto const& item:textureFields)
            connect(item.widget,QOverload<int>::of(&QComboBox::currentIndexChanged),
                    &dialog,[updateGpu](int){updateGpu();});
        updateGpu();
        QTimer::singleShot(0,&dialog,[gpuPreview]{gpuPreview->start();});
        auto* buttons=new QDialogButtonBox(
            QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);
        auto* applyButton=buttons->addButton("Apply",QDialogButtonBox::ApplyRole);
        applyButton->setObjectName("materialEditorApplyButton");
        applyButton->setToolTip("Compile and write the current YMAT, keeping the Material Editor open.");
        layout->addWidget(buttons);
        auto* applyStatus=new QLabel(&dialog);
        applyStatus->setObjectName("materialEditorApplyStatus");
        applyStatus->setStyleSheet("color:#93b9cf;font-size:11px");
        layout->addWidget(applyStatus);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        auto persistMaterial=[&,root](bool closeAfterSave) {
            QJsonObject edited=editedDescriptor();
            QString graphError;
            if(!graphEditor->validate(&graphError)) {
                tabs->setCurrentWidget(visualWorkspace);
                QMessageBox::warning(&dialog,"Material Graph rejected",graphError);
                return;
            }
            if(graphEditor->enabled())edited.insert("graph",graphEditor->graph());
            else edited.remove("graph");
            try {
                auto xml=material_library_edit::patch_descriptor_xml(
                    opened.xml,edited.value("name").toString(),edited);
                assetService->replaceYmatXml(
                    utf8(reference),xml,opened.revision);
                if(closeAfterSave)dialog.accept();
                else {
                    // The next Apply/Save must use the NEW asset revision.
                    // Otherwise a second Apply would conflict with our own edit.
                    opened=assetService->read(utf8(reference));
                    browser_->refresh();
                    viewport_->setAssetSources(
                        project_sky::find_root(file_),file_);
                    refreshMaterialChoices(true);
                    updateInspector();
                    applyStatus->setText(
                        "Applied to YMAT. Material cache and viewport refreshed.");
                }
            }catch(std::exception const& e) {
                QMessageBox::warning(&dialog,"Material rejected",from8(e.what()));
            }
        };
        connect(buttons->button(QDialogButtonBox::Save),&QPushButton::clicked,
                &dialog,[persistMaterial]{persistMaterial(true);});
        connect(applyButton,&QPushButton::clicked,
                &dialog,[persistMaterial]{persistMaterial(false);});
        if(dialog.exec()==QDialog::Accepted) {
            browser_->refresh();
            // Re-resolve the VFS and invalidate cached material texels and
            // GPU draws. The next editor frame uses the newly saved PBR
            // factors/textures rather than the old cached material.
            viewport_->setAssetSources(project_sky::find_root(file_),file_);
            refreshMaterialChoices(true);
            updateInspector();
            viewport_->update();
            log("Saved and reloaded GPU material: "+reference);
        }
    }catch(std::exception const& e) {
        QMessageBox::warning(this,"Material Editor",from8(e.what()));
    }
}
void QtEditorWindow::createMaterial() {
    if(file_.empty()) {
        QMessageBox::information(this,"Project Required",
            "Save or open a scene to create a project-local material.");
        return;
    }
    bool accepted=false;
    auto name=QInputDialog::getText(this,"New Material",
        "Material name:",QLineEdit::Normal,"NewMaterial",&accepted).trimmed();
    if(!accepted)return;
    if(name.isEmpty() || name.size()>80 ||
       name.contains('/') || name.contains('\\') ||
       name.contains(':') || name=="." || name=="..") {
        QMessageBox::warning(this,"Invalid Material","Choose a safe material name.");
        return;
    }
    QDir dir(folderRoot(file_));
    if(!dir.mkpath("Materials")) {
        log("Failed to create Materials directory");return;
    }
    auto material=dir.filePath("Materials/"+name+".ymat");
    if(QFileInfo::exists(material)) {
        QMessageBox::warning(this,"Existing Material","A material with that name exists.");
        return;
    }
    QJsonObject attributes{
        {"schema",1},{"name",name},{"shader","standard_lit"},
        {"base_color","#d4dbe5"},{"metallic",0.0},
        {"roughness",0.65},{"base_color_texture",""}};
    try {
        material_authoring::save_descriptor(native(folderRoot(file_)),
            "Materials/"+name+".ymat",attributes);
    }catch(std::exception const& e) {
        QMessageBox::warning(this,"Create Material",from8(e.what()));
        return;
    }
    browser_->refresh();
    refreshMaterialChoices(true);
    updateInspector();
    log("Created native XML YMAT: "+material);
}
}
