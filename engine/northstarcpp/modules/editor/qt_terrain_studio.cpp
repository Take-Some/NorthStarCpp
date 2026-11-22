#include "qt_terrain_studio.hpp"
#include "qt_editor_viewport.hpp"
#include "qt_landscape_heightmap.hpp"
#include <northstarcpp/terrain_authoring.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <QComboBox>
#include <QCheckBox>
#include <QToolButton>
#include <QCoreApplication>
#include <QIcon>
#include <QPointer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QMainWindow>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFileInfo>
#include <QFileDialog>
#include <QGroupBox>
#include <QInputDialog>
#include <QStyle>
#include <QTabBar>
#include <QPolygonF>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace northstarcpp::editor {
namespace {
namespace fs=std::filesystem;
namespace pt=boost::property_tree;
using world::TerrainBrush;
using world::TerrainBrushMode;
using world::TerrainEditDocument;
using world::TerrainProvider;
using world::TerrainConfig;
using LandscapeCorners=std::array<Vector3,4>;

class TerrainCanvas final : public QWidget {
public:
    TerrainCanvas(TerrainProvider const& base,TerrainEditDocument const& edits,
                  QWidget* parent=nullptr)
        :QWidget(parent),base_(base),edits_(edits) {
        setMinimumSize(350,350);
        setMouseTracking(true);
    }
    double centerX=0,centerZ=0,span=512;
    std::function<void(double,double,bool)> onStroke;
    std::function<void()> onStrokeBegin,onStrokeEnd;
    std::function<void(double,double)> onManageClick;
    bool manageMode=false;
    std::optional<world::ChunkKey> selectedComponent;
    std::optional<LandscapeCorners> regionOutline;
    std::vector<Vector3> splineOutline;
protected:
    void paintEvent(QPaintEvent*) override {
        constexpr int resolution=160;
        QImage pixels(resolution,resolution,QImage::Format_RGB32);
        for(int py=0;py<resolution;++py) {
            auto* row=reinterpret_cast<QRgb*>(pixels.scanLine(py));
            for(int px=0;px<resolution;++px) {
                double x=centerX+(double(px)+.5-resolution/2.)*span/resolution;
                double z=centerZ+(double(py)+.5-resolution/2.)*span/resolution;
                auto local=base_.world_to_local(x,z);
                double elevation=base_.height(x,z)+
                    edits_.height_delta(local.x,local.z);
                auto splat=edits_.weights(local.x,local.z);
                int gray=std::clamp(int(112+elevation*4.5),25,220);
                int r=std::clamp(int(gray*(1.-.35*splat[1])),0,255);
                int g=std::clamp(int(gray*(1.+.35*splat[1])),0,255);
                int b=std::clamp(int(gray*(1.-.4*splat[2])),0,255);
                row[px]=edits_.visibility_hole(local.x,local.z)?qRgb(22,24,31):qRgb(r,g,b);
            }
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing,true);
        painter.drawImage(rect(),pixels);
        painter.setPen(QColor(255,255,255,42));
        for(int i=1;i<8;++i) {
            const int x=width()*i/8,z=height()*i/8;
            painter.drawLine(x,0,x,height());
            painter.drawLine(0,z,width(),z);
        }
        if(base_.config().finite) {
            auto const& cfg=base_.config();
            auto const total=std::uint64_t(cfg.components_x)*cfg.components_z;
            if(total<=4096) {
                for(std::uint32_t cz=0;cz<cfg.components_z;++cz)
                for(std::uint32_t cx=0;cx<cfg.components_x;++cx) {
                    QPolygonF outline;
                    for(auto const& uv:std::array<std::array<double,2>,4>{{
                        {{0,0}},{{1,0}},{{1,1}},{{0,1}}}}) {
                        double lx=(double(cx)+uv[0]-cfg.components_x*.5)*cfg.width_m;
                        double lz=(double(cz)+uv[1]-cfg.components_z*.5)*cfg.width_m;
                        auto world=base_.local_to_world(lx,lz);
                        outline<<QPointF((world.x-centerX)/span*width()+width()*.5,
                                         (world.z-centerZ)/span*height()+height()*.5);
                    }
                    bool enabled=edits_.component_enabled({int(cx),int(cz)});
                    bool selected=selectedComponent &&
                        selectedComponent->x==int(cx)&&selectedComponent->z==int(cz);
                    if(!enabled)painter.setBrush(QColor(20,21,25,135));
                    else if(selected)painter.setBrush(QColor(242,184,67,85));
                    else painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(selected?QColor(250,206,73):
                        enabled?QColor(50,218,187,110):QColor(190,65,75,150),
                        selected?2.5:1.));
                    painter.drawPolygon(outline);
                }
            }
        }
        if(regionOutline) {
            QPolygonF outline;
            for(const auto& corner:*regionOutline)
                outline<<QPointF((corner.x-centerX)/span*width()+width()*.5,
                                 (corner.z-centerZ)/span*height()+height()*.5);
            painter.setPen(QPen(QColor(255,201,107),2));
            painter.setBrush(QColor(255,201,107,42));
            painter.drawPolygon(outline);
        }
        if(!splineOutline.empty()) {
            QPolygonF path;
            for(const auto& point:splineOutline)
                path<<QPointF((point.x-centerX)/span*width()+width()*.5,
                              (point.z-centerZ)/span*height()+height()*.5);
            painter.setPen(QPen(QColor(255,201,107),2));
            painter.setBrush(QColor(255,201,107));
            painter.drawPolyline(path);
            for(const auto& point:path)painter.drawEllipse(point,3.,3.);
        }
        painter.setPen(QPen(QColor(140,229,124),2));
        painter.setBrush(QColor(36,176,63,220));
        for(auto const& foliage:edits_.foliage()) {
            auto world=base_.local_to_world(foliage.x,foliage.z);
            const auto u=(world.x-centerX)/span+.5;
            const auto v=(world.z-centerZ)/span+.5;
            if(u<0||u>1||v<0||v>1)continue;
            painter.drawEllipse(QPointF(u*width(),v*height()),2.5,2.5);
        }
        painter.setPen(QPen(QColor(255,210,75),1));
        painter.drawLine(width()/2-9,height()/2,width()/2+9,height()/2);
        painter.drawLine(width()/2,height()/2-9,width()/2,height()/2+9);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if(event->button()==Qt::LeftButton) {
            if(manageMode) {
                auto x=centerX+(double(event->position().x())/width()-.5)*span;
                auto z=centerZ+(double(event->position().y())/height()-.5)*span;
                if(onManageClick)onManageClick(x,z);
            } else {
                if(onStrokeBegin)onStrokeBegin();
                stamp(event->position().toPoint(),event->modifiers().testFlag(Qt::ShiftModifier));
            }
        }
        else QWidget::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if(!manageMode && event->button()==Qt::LeftButton && onStrokeEnd)
            onStrokeEnd();
        QWidget::mouseReleaseEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if(!manageMode && (event->buttons() & Qt::LeftButton)) {
            if((event->position().toPoint()-last_).manhattanLength()>=8)
                stamp(event->position().toPoint(),event->modifiers().testFlag(Qt::ShiftModifier));
        } else QWidget::mouseMoveEvent(event);
    }
private:
    TerrainProvider const& base_;
    TerrainEditDocument const& edits_;
    QPoint last_{-999,-999};
    void stamp(QPoint point,bool subtract) {
        if(!onStroke||width()<=0||height()<=0)return;
        last_=point;
        const double x=centerX+(double(point.x())/width()-.5)*span;
        const double z=centerZ+(double(point.y())/height()-.5)*span;
        onStroke(x,z,subtract);
        update();
    }
};
class TerrainStudioDialog final : public QDialog {
public:
    TerrainStudioDialog(QWidget* parent,fs::path scene,std::string follow,
                        double startX,double startZ,QtEditorViewport* viewport,
                        LandscapeCreateCallback create,
                        std::optional<LandscapeCreateRequest> selected,bool docked=false)
        :QDialog(parent),viewport_(viewport),on_create_(std::move(create)),
         selected_landscape_(std::move(selected)),docked_(docked),project_(std::move(scene).parent_path()),
         config_path_(project_/"assets/streaming/procedural_terrain.json") {
        if(fs::is_regular_file(config_path_))
            pt::read_json(config_path_.string(),configuration_);
        config_.seed=configuration_.get<std::uint32_t>("seed",config_.seed);
        config_.width_m=configuration_.get<double>("chunk_width_m",config_.width_m);
        config_.quads_per_axis=configuration_.get<std::uint32_t>(
            "render_quads",config_.quads_per_axis);
        config_.sections_per_axis=configuration_.get<std::uint32_t>("sections_per_axis",1u);
        config_.collision_quads=configuration_.get<std::uint32_t>(
            "collision_quads",config_.collision_quads);
        config_.radius=configuration_.get<std::uint32_t>("radius_chunks",config_.radius);
        config_.max_lod=configuration_.get<std::uint32_t>("max_lod",config_.max_lod);
        config_.vertical_scale_m=configuration_.get<double>(
            "vertical_scale_m",config_.vertical_scale_m);
        config_.base_height_m=configuration_.get<double>(
            "base_height_m",config_.base_height_m);
        config_.finite=configuration_.get<bool>("finite",false);
        config_.components_x=configuration_.get<std::uint32_t>("components_x",0);
        config_.components_z=configuration_.get<std::uint32_t>("components_z",0);
        config_.origin_x=configuration_.get<double>("origin_x",0.);
        config_.origin_y=configuration_.get<double>("origin_y",0.);
        config_.origin_z=configuration_.get<double>("origin_z",0.);
        config_.yaw_degrees=configuration_.get<double>("yaw_degrees",0.);
        if(selected_landscape_) {
            config_=selected_landscape_->definition.terrain;
            config_.finite=true;
            config_.components_x=selected_landscape_->definition.components_x;
            config_.components_z=selected_landscape_->definition.components_z;
            config_.origin_x=selected_landscape_->position.x;
            config_.origin_y=selected_landscape_->position.y;
            config_.origin_z=selected_landscape_->position.z;
            config_.yaw_degrees=selected_landscape_->yaw_degrees;
        }
        config_.validate();
        base_=TerrainProvider(config_);
        auto reference=selected_landscape_?selected_landscape_->definition.asset:
            configuration_.get<std::string>(
                "edit_asset","assets/streaming/landscape.nterrain.xml");
        if(reference.size()>300 || reference.rfind("assets/streaming/",0)!=0 ||
           reference.find("..")!=std::string::npos ||
           reference.find('\\')!=std::string::npos ||
           reference.find(':')!=std::string::npos)
            throw std::invalid_argument("Unsafe project terrain asset path");
        reference_=reference;
        asset_path_=project_/reference_;
        const bool hasAsset=fs::is_regular_file(asset_path_);
        hasExistingTerrain_=selected_landscape_.has_value() || hasAsset ||
            configuration_.get<bool>("enabled",false);
        if(hasAsset)
            document_=TerrainEditDocument::load(asset_path_);
        else document_=TerrainEditDocument(config_);
        // Detect changed grid before the author edits it. Never silently
        // resample or overwrite an incompatible authored landscape.
        document_.reconcile_layout(config_);
        setWindowTitle("NorthStar | Terrain & Landscape Studio");
        resize(docked_?420:1100,docked_?800:850);
        setModal(viewport==nullptr);
        auto* main=new QHBoxLayout(this);
        main->setContentsMargins(docked_?4:8,docked_?4:8,docked_?4:8,docked_?4:8);
        main->setSpacing(docked_?3:8);
        if(docked_)main->setDirection(QBoxLayout::TopToBottom);
        canvas_=new TerrainCanvas(base_,document_,this);
        canvas_->setFocusPolicy(Qt::ClickFocus);
        canvas_->installEventFilter(this);
        if(viewport_)viewport_->installEventFilter(this);
        if(docked_) {
            canvas_->setMinimumSize(0,0);
            canvas_->setFixedHeight(205);
            canvas_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        }
        canvas_->centerX=std::clamp(startX,-9.e6,9.e6);
        canvas_->centerZ=std::clamp(startZ,-9.e6,9.e6);
        if(!docked_)main->addWidget(canvas_,3);
        auto* panel=new QWidget(this);
        panel->setMinimumWidth(docked_?0:280);
        auto* side=new QVBoxLayout(panel);
        side->setContentsMargins(docked_?4:8,docked_?2:8,docked_?4:8,docked_?2:8);
        side->setSpacing(docked_?5:8);
        auto* viewActions=new QHBoxLayout;
        viewActions->setContentsMargins(0,0,0,0);
        overviewToggle_=new QPushButton("2D Overview",panel);
        overviewToggle_->setObjectName("landscapeOverviewToggle");
        overviewToggle_->setCheckable(true);
        overviewToggle_->setToolTip("Show the top-down map and its view settings");
        viewActions->addWidget(overviewToggle_);
        if(viewport_) {
            focusTerrain_=new QPushButton("Focus Landscape",panel);
            focusTerrain_->setObjectName("landscapeFocusButton");
            focusTerrain_->setToolTip("Frame the landscape in the 3D viewport");
            viewActions->addWidget(focusTerrain_);
            connect(focusTerrain_,&QPushButton::clicked,this,[this] {
                if(viewport_)viewport_->frameLandscape(config_);
            });
        }
        viewActions->addStretch(1);
        auto* scroll=new QScrollArea(panel);
        scroll->setObjectName("landscapeSettingsScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto* content=new QWidget(scroll);
        auto* scrollContent=new QVBoxLayout(content);
        scrollContent->setContentsMargins(6,4,6,8);
        scrollContent->setSpacing(7);
        modeTabs_=new QTabBar(panel);
        modeTabs_->setObjectName("landscapeModeTabs");
        modeTabs_->addTab("Manage");
        modeTabs_->addTab("Sculpt");
        modeTabs_->addTab("Paint");
        modeTabs_->addTab("Foliage");
        // Tabs stay pinned when the settings form scrolls.
        modeTabs_->setExpanding(true);
        modeTabs_->setUsesScrollButtons(true);
        modeTabs_->setElideMode(Qt::ElideRight);
        modeTabs_->setAccessibleName("Landscape mode");
        side->addWidget(modeTabs_);
        landscapeName_=new QLabel(panel);
        landscapeName_->setWordWrap(true);
        landscapeName_->setObjectName("landscapeActiveName");
        if(selected_landscape_)
            landscapeName_->setText(QString::fromStdString(selected_landscape_->name));
        else if(hasExistingTerrain_)
            landscapeName_->setText("Streaming Terrain");
        landscapeName_->setVisible(!landscapeName_->text().isEmpty());
        side->addWidget(landscapeName_);
        toolSelector_=new QWidget(panel);
        auto* toolRow=new QHBoxLayout(toolSelector_);
        toolRow->setContentsMargins(0,0,0,0);
        auto* toolLabel=new QLabel("&Tool",panel);
        mode_=new QComboBox(panel);
        mode_->setObjectName("landscapeSculptTool");
        mode_->setAccessibleName("Landscape tool");
        mode_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        mode_->setMinimumContentsLength(12);
        mode_->setIconSize(QSize(20,20));
        toolLabel->setBuddy(mode_);
        toolRow->addWidget(toolLabel);
        toolRow->addWidget(mode_,1);
        side->addWidget(toolSelector_);
        side->addLayout(viewActions);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setWidget(content);
        side->addWidget(scroll,1);
        brushGroup_=new QGroupBox("Brush Settings",content);
        brushGroup_->setObjectName("landscapeBrushSettings");
        brushForm_=makeForm(brushGroup_);
        toolGroup_=new QGroupBox("Tool Settings",content);
        toolGroup_->setObjectName("landscapeToolSettings");
        toolForm_=makeForm(toolGroup_);
        targetsGroup_=new QGroupBox("Target Layers",content);
        targetsGroup_->setObjectName("landscapeTargetLayers");
        targetForm_=makeForm(targetsGroup_);
        radius_=makeDouble(minimumBrushRadius(),512,18,1);
        falloffWidth_=makeDouble(0,100,100,5);
        falloffWidth_->setObjectName("landscapeFalloffPercent");
        profile_=new QComboBox(panel);
        profile_->setObjectName("landscapeBrushProfile");
        profile_->addItem("Smooth",int(world::TerrainBrushFalloff::Smooth));
        profile_->addItem("Linear",int(world::TerrainBrushFalloff::Linear));
        profile_->addItem("Spherical",int(world::TerrainBrushFalloff::Spherical));
        profile_->addItem("Tip",int(world::TerrainBrushFalloff::Tip));
        shape_=new QComboBox(panel);
        shape_->setObjectName("landscapeBrushShape");
        shape_->addItem("Circle",int(world::TerrainBrushShape::Circle));
        shape_->addItem("Alpha Stamp",int(world::TerrainBrushShape::Alpha));
        shape_->addItem("Pattern",int(world::TerrainBrushShape::Pattern));
        strength_=makeDouble(0,100,1,.1);
        clay_=new QCheckBox("Use Clay Brush",panel);
        clay_->setObjectName("landscapeUseClayBrush");
        noiseScale_=makeDouble(.05,10000.,16.,1.);
        noiseScale_->setObjectName("landscapeNoiseScale");
        noiseMode_=new QComboBox(panel);
        noiseMode_->setObjectName("landscapeNoiseMode");
        noiseMode_->addItems({"Both","Add","Subtract"});
        layerTarget_=makeDouble(0.,1.,.5,.05);
        target_=makeDouble(-10000,10000,0,.5);
        flattenPick_=new QCheckBox("Sample height at stroke start",panel);
        flattenPick_->setChecked(true);
        flattenDirection_=new QComboBox(panel);
        flattenDirection_->addItems({"Both directions","Raise only","Lower only"});
        target_->setEnabled(false);
        connect(flattenPick_,&QCheckBox::toggled,this,[this](bool sample) {
            target_->setEnabled(!sample);
        });
        radius_->setObjectName("landscapeBrushRadius");
        radius_->setToolTip("Brush radius in meters. Use [ and ] over the viewport.");
        strength_->setObjectName("landscapeBrushStrength");
        target_->setObjectName("landscapeFlattenHeight");
        layer_=new QComboBox(panel);
        for(int i=0;i<4;++i)layer_->addItem(QString("Layer %1").arg(i),i);
        material_=new QLineEdit(panel);
        material_->setObjectName("landscapeYmatReference");
        material_->setPlaceholderText("materials/land.ymat@grass");
        species_=new QLineEdit(panel);
        species_->setObjectName("landscapeFoliagePrefab");
        species_->setPlaceholderText("prefabs/trees/oak.nprefab");
        count_=new QSpinBox(panel);
        count_->setRange(1,1000); count_->setValue(12);
        centerX_=makeDouble(-9.e6,9.e6,canvas_->centerX,64);
        centerZ_=makeDouble(-9.e6,9.e6,canvas_->centerZ,64);
        span_=makeDouble(64,8192,512,64);
        followEntity_=selected_landscape_?selected_landscape_->name:
            configuration_.get<std::string>("follow_entity",follow);
        brushForm_->addRow("Brush &type",shape_);
        brushForm_->addRow("&Radius (m)",radius_);
        brushForm_->addRow("&Strength",strength_);
        brushForm_->addRow("Falloff (%)",falloffWidth_);
        brushForm_->addRow("Falloff profile",profile_);
        visibilityHint_=new QLabel(toolGroup_);
        visibilityHint_->setWordWrap(true);
        toolForm_->addRow(visibilityHint_);
        toolForm_->addRow(clay_);
        toolForm_->addRow("Noise mode",noiseMode_);
        toolForm_->addRow("Noise scale (m)",noiseScale_);
        toolForm_->addRow("Target layer weight",layerTarget_);
        toolForm_->addRow(flattenPick_);
        toolForm_->addRow("Target height (m)",target_);
        toolForm_->addRow("Flatten direction",flattenDirection_);
        targetForm_->addRow("Slot",layer_);
        targetForm_->addRow("Material (YMAT)",material_);
        targetForm_->addRow("Foliage prefab",species_);
        toolForm_->addRow("Instances per stamp",count_);

        overviewGroup_=new QGroupBox("2D View Settings",content);
        overviewGroup_->setObjectName("landscapeOverviewSettings");
        auto* overviewForm=makeForm(overviewGroup_);
        if(docked_)overviewForm->addRow(canvas_);
        overviewForm->addRow("Center X (m)",centerX_);
        overviewForm->addRow("Center Z (m)",centerZ_);
        overviewForm->addRow("Width (m)",span_);
        overviewGroup_->hide();
        scrollContent->addWidget(overviewGroup_);
        if(on_create_ && !selected_landscape_)setupManage(scrollContent,startX,startZ);
        setupComponentTools(scrollContent);
        setupHeightmapTools(scrollContent);
        scrollContent->addWidget(targetsGroup_);
        scrollContent->addWidget(toolGroup_);
        scrollContent->addWidget(brushGroup_);
        setupAdvancedBrushSettings(scrollContent);
        setupRegionTools(scrollContent);
        setupSplineTools(scrollContent);
        setupEditLayers(scrollContent);
        scrollContent->addStretch(1);
        label_=new QLabel(panel);
        label_->setObjectName("landscapeStatus");
        label_->setWordWrap(true);
        label_->hide();
        side->addWidget(label_);
        if(viewport_)
            connect(viewport_,&QtEditorViewport::terrainBrushMissed,this,
                    [this](QString const& message){setStatus(message);});

        auto* buttons=new QDialogButtonBox(docked_?QDialogButtonBox::Save:
                            QDialogButtonBox::Save|QDialogButtonBox::Cancel,panel);
        buttons->setObjectName("landscapeActions");
        saveButton_=buttons->button(QDialogButtonBox::Save);
        saveButton_->setText("Save Terrain");
        saveButton_->setToolTip("Save height, materials and foliage edits to the terrain asset");
        undoButton_=buttons->addButton("Undo",QDialogButtonBox::ActionRole);
        redoButton_=buttons->addButton("Redo",QDialogButtonBox::ActionRole);
        side->addWidget(buttons);
        main->addWidget(panel,2);
        connect(overviewToggle_,&QPushButton::toggled,this,[this,scroll](bool visible) {
            overviewGroup_->setVisible(visible);
            if(visible)scroll->ensureWidgetVisible(overviewGroup_,0,0);
        });
        connect(layer_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,[this]{refreshReferences();});
        connect(material_,&QLineEdit::editingFinished,this,
                [this]{updateReference(false);});
        connect(species_,&QLineEdit::editingFinished,this,
                [this]{updateReference(true);});
        undoButton_->setToolTip("Undo landscape edit (Ctrl+Z in the viewport)");
        redoButton_->setToolTip("Redo landscape edit (Ctrl+Y in the viewport)");
        connect(undoButton_,&QPushButton::clicked,this,[this]{changeHistory(false);});
        connect(redoButton_,&QPushButton::clicked,this,[this]{changeHistory(true);});
        auto move=[this] {
            canvas_->centerX=centerX_->value();
            canvas_->centerZ=centerZ_->value();
            canvas_->span=span_->value();
            canvas_->update();
        };
        connect(centerX_,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this,[move](double){move();});
        connect(centerZ_,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this,[move](double){move();});
        connect(span_,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this,[move](double){move();});
        canvas_->onStroke=[this](double x,double z,bool subtract) {
            paintAt(x,z,subtract);
        };
        canvas_->onManageClick=[this](double x,double z) {
            if(mode_->currentData().toInt()==componentTool)manageAt(x,z);
        };
        canvas_->onStrokeBegin=[this]{beginStroke();};
        canvas_->onStrokeEnd=[this]{endStroke();};
        connect(modeTabs_,&QTabBar::currentChanged,this,[this,scroll](int mode) {
            setEditorMode(mode);
            scroll->verticalScrollBar()->setValue(0);
        });
        connect(mode_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,
                [this,scroll](int index) {
                    if(index<0)return;
                    rememberedTools_[std::size_t(modeTabs_->currentIndex())]=mode_->currentData().toInt();
                    activateTool();
                    scroll->verticalScrollBar()->setValue(0);
                });
        updateTargetAvailability();
        const int initialMode=(selected_landscape_ || on_create_)?0:1;
        if(modeTabs_->currentIndex()==initialMode)setEditorMode(initialMode);
        else modeTabs_->setCurrentIndex(initialMode);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,this,[this] {
            if(save(!docked_) && docked_)setStatus("Landscape saved");
        });
        refreshReferences();refresh();
        updateHistoryActions();
        if(viewport_) {
            setWindowTitle("Landscape");
            connect(radius_,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                    this,[this](double){bindViewport();});
            connect(falloffWidth_,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                    this,[this](double){bindViewport();});
        }
    }
    ~TerrainStudioDialog() override {
        deactivateViewport();
        if(viewport_)viewport_->clearTerrainPreview();
    }
protected:
    void showEvent(QShowEvent* event) override {
        QDialog::showEvent(event);
        if(!viewport_)return;
        viewportEditing_=true;
        bindViewport();
        updateRegionOutline();
        updatePlacementPreview();
    }
    void hideEvent(QHideEvent* event) override {
        deactivateViewport();
        QDialog::hideEvent(event);
    }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if((watched!=canvas_ && (watched!=viewport_.data() || !viewportEditing_)) ||
           (event->type()!=QEvent::ShortcutOverride && event->type()!=QEvent::KeyPress))
            return QDialog::eventFilter(watched,event);
        auto* key=static_cast<QKeyEvent*>(event);
        const auto modifiers=key->modifiers();
        const bool decrease=key->key()==Qt::Key_BracketLeft;
        const bool increase=key->key()==Qt::Key_BracketRight;
        if((decrease || increase) && modifiers==Qt::NoModifier && usingBrushTool()) {
            if(event->type()==QEvent::KeyPress && !strokeBefore_)
                radius_->setValue(radius_->value()*(increase?1.15:1./1.15));
            key->accept();
            return true;
        }
        const bool undo=key->key()==Qt::Key_Z && modifiers==Qt::ControlModifier;
        const bool redo=(key->key()==Qt::Key_Y && modifiers==Qt::ControlModifier) ||
            (key->key()==Qt::Key_Z && modifiers==(Qt::ControlModifier|Qt::ShiftModifier));
        if((undo && !undo_.empty()) || (redo && !redo_.empty())) {
            if(event->type()==QEvent::KeyPress)changeHistory(redo);
            key->accept();
            return true;
        }
        return QDialog::eventFilter(watched,event);
    }
private:
    QPointer<QtEditorViewport> viewport_;
    LandscapeCreateCallback on_create_;
    std::optional<LandscapeCreateRequest> selected_landscape_;
    bool docked_=false,hasExistingTerrain_=false;
    bool viewportEditing_=false;
    fs::path project_,config_path_,asset_path_;
    std::string reference_,followEntity_;
    pt::ptree configuration_;
    TerrainConfig config_{};
    TerrainProvider base_{};
    TerrainEditDocument document_{};
    std::vector<TerrainEditDocument> undo_,redo_;
    std::optional<TerrainEditDocument> strokeBefore_;
    std::array<int,4> rememberedTools_{0,int(TerrainBrushMode::Raise),
        int(TerrainBrushMode::Paint),int(TerrainBrushMode::FoliageScatter)};
    bool subtractStroke_=false;
    QTabBar* modeTabs_{};
    QPushButton *overviewToggle_{},*focusTerrain_{},*saveButton_{};
    QFormLayout *brushForm_{},*toolForm_{},*targetForm_{},*advancedForm_{},*textureForm_{};
    QGroupBox *brushGroup_{},*toolGroup_{},*targetsGroup_{},*overviewGroup_{};
    QGroupBox *createGroup_{},*advancedGroup_{},*textureGroup_{};
    QPushButton *undoButton_{},*redoButton_{};
    QLabel* landscapeName_{};
    QWidget* toolSelector_{};
    QToolButton* advancedToggle_{};
    QComboBox *profile_{},*shape_{},*flattenDirection_{};
    QDoubleSpinBox *falloffWidth_{},*brushPressure_{},*brushClampMin_{},
                    *brushClampMax_{},*alphaAngle_{},*patternTile_{};
    QSpinBox *smoothKernel_{},*erosionIterations_{};
    QDoubleSpinBox *talus_{},*rain_{},*sedimentCapacity_{},*evaporation_{};
    QCheckBox *clampEnabled_{},*flattenPick_{},*clay_{},*alphaFollow_{};
    QComboBox *noiseMode_{},*alphaChannel_{};
    QDoubleSpinBox *noiseScale_{},*layerTarget_{};
    QImage brushTexture_;
    std::optional<std::pair<double,double>> lastStamp_;
    double stampAngle_=0.;
    QPushButton* alphaChoose_{};
    QLabel* alphaName_{};
    std::shared_ptr<world::TerrainBrushMask> activeAlphaMask_;
    std::optional<std::pair<double,double>> rampAnchor_;
    bool flattenCaptured_=false;
    double tablet_pressure_=1.0;
    bool rampCanComplete_=false,rampCompleted_=false;
    static constexpr int regionTool=100,mirrorTool=101,splineTool=102;
    static constexpr int createTool=103,componentTool=104,heightmapTool=105;
    QGroupBox* splineTools_{};
    QComboBox* splinePoints_{};
    QDoubleSpinBox *splineWidth_{},*splineFalloff_{},*splineHeight_{};
    QCheckBox* relocatePoint_{};
    QPushButton* removePoint_{};
    bool splineClicked_=false;
    QGroupBox* regionTools_{};
    QComboBox* mirrorDirection_{};
    QPushButton *regionCopy_{},*regionPaste_{},*regionMirror_{};
    std::optional<std::pair<double,double>> regionAnchor_;
    std::optional<world::TerrainHeightRegion> selectedRegion_,heightClipboard_;
    bool regionClicked_=false,placeClipboard_=false;
    QGroupBox *componentTools_{},*heightmapTools_{},*editLayers_{};
    QComboBox* activeLayer_{};
    QToolButton* layerProperties_{};
    QWidget* layerActions_{};
    QLineEdit* editLayerName_{};
    QDoubleSpinBox* editLayerOpacity_{};
    QCheckBox *editLayerVisible_{},*editLayerLocked_{},*landEnableLayers_{};
    QPushButton *moveLayerUp_{},*moveLayerDown_{},*removeLayer_{};
    QLabel* visibilityHint_{};
    QDoubleSpinBox *heightmapMin_{},*heightmapMax_{};
    QCheckBox *heightmapFlip_{},*heightmapResample_{};
    QLabel* heightmapSize_{};
    QLineEdit* landFile_{};
    QDoubleSpinBox *landMin_{},*landMax_{};
    QCheckBox *landFlip_{},*landResample_{};
    QLabel* landResolution_{};
    QComboBox* manageAction_{};
    QLabel* managedCellLabel_{};
    std::optional<world::ChunkKey> selectedCell_;
    TerrainCanvas* canvas_{};
    QComboBox *mode_{},*layer_{};
    QDoubleSpinBox *radius_{},*strength_{},*target_{};
    QDoubleSpinBox *centerX_{},*centerZ_{},*span_{};
    QSpinBox* count_{};
    QLineEdit *material_{},*species_{};
    QLabel* label_{};
    QLineEdit *landName_{},*landMaterial_{};
    QSpinBox *landCountX_{},*landCountZ_{};
    QComboBox *landSource_{},*landQuads_{},*landSections_{};
    QDoubleSpinBox *landWidth_{},*landX_{},*landY_{},*landZ_{},*landYaw_{};
    QPushButton *landCreate_{};
    QFormLayout* makeForm(QWidget* parent) const {
        auto* form=new QFormLayout(parent);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setVerticalSpacing(docked_?5:8);
        return form;
    }
    void setupAdvancedBrushSettings(QVBoxLayout* layout) {
        advancedToggle_=new QToolButton(this);
        advancedToggle_->setObjectName("landscapeBrushAdvancedToggle");
        advancedToggle_->setText("Advanced");
        advancedToggle_->setCheckable(true);
        advancedToggle_->setArrowType(Qt::RightArrow);
        advancedToggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        advancedToggle_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        layout->addWidget(advancedToggle_);
        advancedGroup_=new QGroupBox("Brush Limits",this);
        advancedGroup_->setObjectName("landscapeBrushAdvanced");
        advancedForm_=makeForm(advancedGroup_);
        textureGroup_=new QGroupBox("Brush Texture",this);
        textureGroup_->setObjectName("landscapeBrushTexture");
        textureForm_=makeForm(textureGroup_);
        layout->insertWidget(layout->indexOf(advancedToggle_),textureGroup_);
        brushPressure_=makeDouble(0,1,1,.05);
        brushPressure_->setObjectName("landscapeBrushPressure");
        clampEnabled_=new QCheckBox("Clamp final height",advancedGroup_);
        clampEnabled_->setChecked(true);
        clampEnabled_->setObjectName("landscapeClampEnabled");
        brushClampMin_=makeDouble(-10000,10000,-10000,5);
        brushClampMin_->setObjectName("landscapeClampMin");
        brushClampMax_=makeDouble(-10000,10000,10000,5);
        brushClampMax_->setObjectName("landscapeClampMax");
        smoothKernel_=new QSpinBox(advancedGroup_);
        smoothKernel_->setRange(1,16);
        smoothKernel_->setValue(1);
        smoothKernel_->setObjectName("landscapeSmoothKernel");
        erosionIterations_=new QSpinBox(advancedGroup_);
        erosionIterations_->setRange(1,64);
        erosionIterations_->setValue(8);
        talus_=makeDouble(0.,5.,.05,.05);
        rain_=makeDouble(0.,10.,.20,.05);
        sedimentCapacity_=makeDouble(0.,10.,1.,.1);
        evaporation_=makeDouble(0.,1.,.28,.05);
        alphaAngle_=makeDouble(-360,360,0,5);
        alphaAngle_->setObjectName("landscapeAlphaRotation");
        patternTile_=makeDouble(.25,1024,16,2);
        patternTile_->setObjectName("landscapePatternTile");
        alphaFollow_=new QCheckBox("Follow stroke direction",advancedGroup_);
        alphaFollow_->setChecked(true);
        alphaChannel_=new QComboBox(advancedGroup_);
        alphaChannel_->addItems({"Luminance","Red","Green","Blue","Alpha"});
        alphaChoose_=new QPushButton("Load brush texture…",advancedGroup_);
        alphaChoose_->setObjectName("landscapeAlphaChoose");
        alphaName_=new QLabel(textureGroup_);
        alphaName_->hide();
        alphaName_->setWordWrap(true);
        advancedForm_->addRow("Pressure multiplier",brushPressure_);
        advancedForm_->addRow(clampEnabled_);
        advancedForm_->addRow("Min height (m)",brushClampMin_);
        advancedForm_->addRow("Max height (m)",brushClampMax_);
        toolForm_->addRow("Smooth kernel",smoothKernel_);
        toolForm_->addRow("Erosion iterations",erosionIterations_);
        toolForm_->addRow("Talus slope",talus_);
        toolForm_->addRow("Rain per iteration (m)",rain_);
        toolForm_->addRow("Sediment capacity",sedimentCapacity_);
        toolForm_->addRow("Evaporation per iteration",evaporation_);
        textureForm_->addRow(alphaChoose_);
        textureForm_->addRow(alphaName_);
        textureForm_->addRow("Channel",alphaChannel_);
        textureForm_->addRow("Rotation (°)",alphaAngle_);
        textureForm_->addRow(alphaFollow_);
        textureForm_->addRow("Pattern repeat (m)",patternTile_);
        layout->addWidget(advancedGroup_);
        advancedGroup_->hide();
        connect(advancedToggle_,&QToolButton::toggled,this,[this](bool on) {
            advancedToggle_->setArrowType(on?Qt::DownArrow:Qt::RightArrow);
            updateBrushRows();
        });
        connect(clampEnabled_,&QCheckBox::toggled,this,[this](bool){updateBrushRows();});
        connect(shape_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,[this](int){updateBrushRows();});
        connect(alphaChannel_,QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,[this] { rebuildBrushMask(); });
        connect(alphaChoose_,&QPushButton::clicked,this,[this] {
            QString const path=QFileDialog::getOpenFileName(this,
                "Open Alpha / Pattern Brush Texture",{},
                "Image textures (*.png *.jpg *.jpeg *.bmp *.tif *.tiff);;All files (*)");
            if(path.isEmpty())return;
            QImage loaded(path);
            if(loaded.isNull()) {
                QMessageBox::warning(this,"Landscape Brush","Cannot decode alpha texture.");
                return;
            }
            if(loaded.width()>1024 || loaded.height()>1024)
                loaded=loaded.scaled(QSize(1024,1024),
                    Qt::KeepAspectRatio,Qt::SmoothTransformation);
            brushTexture_=loaded.convertToFormat(QImage::Format_ARGB32);
            rebuildBrushMask();
            alphaName_->setText(QFileInfo(path).fileName());
            alphaName_->show();
            alphaName_->setToolTip(path);
        });
    }
    void rebuildBrushMask() {
        if(brushTexture_.isNull())return;
        auto mask=std::make_shared<world::TerrainBrushMask>();
        mask->width=std::uint32_t(brushTexture_.width());
        mask->height=std::uint32_t(brushTexture_.height());
        mask->grayscale.reserve(std::size_t(mask->width)*mask->height);
        const int channel=alphaChannel_->currentIndex();
        for(int y=0;y<brushTexture_.height();++y) {
            auto const* row=reinterpret_cast<const QRgb*>(brushTexture_.constScanLine(y));
            for(int x=0;x<brushTexture_.width();++x) {
                const auto color=row[x];
                const std::array<int,5> values{
                    qGray(color),qRed(color),qGreen(color),qBlue(color),qAlpha(color)};
                mask->grayscale.push_back(std::uint8_t(values[std::size_t(channel)]));
            }
        }
        activeAlphaMask_=std::move(mask);
    }
    void updateBrushRows() {
        const int tab=modeTabs_->currentIndex();
        const int selected=mode_->currentData().toInt();
        const auto mode=TerrainBrushMode(selected);
        const bool brush=usingBrushTool();
        const bool flatten=brush && mode==TerrainBrushMode::Flatten;
        const bool smooth=brush &&
            (mode==TerrainBrushMode::Smooth || mode==TerrainBrushMode::PaintSmooth);
        const bool sculpt=brush && mode==TerrainBrushMode::Raise;
        const bool paint=brush && mode==TerrainBrushMode::Paint;
        const bool noise=brush &&
            (mode==TerrainBrushMode::Noise || mode==TerrainBrushMode::PaintNoise);
        const bool visibility=brush && mode==TerrainBrushMode::Visibility;
        const bool retopo=brush && mode==TerrainBrushMode::Retopologize;
        const bool layerWeight=brush && mode==TerrainBrushMode::PaintFlatten;
        const bool thermal=brush && mode==TerrainBrushMode::Erosion;
        const bool hydraulic=brush && mode==TerrainBrushMode::HydraulicErosion;
        const bool foliageScatter=brush && mode==TerrainBrushMode::FoliageScatter;
        const bool heightLimits=brush && tab==1 && !visibility && !retopo;
        const auto shape=world::TerrainBrushShape(shape_->currentData().toInt());
        const bool patterned=brush && shape!=world::TerrainBrushShape::Circle;
        const bool repeated=shape==world::TerrainBrushShape::Pattern;
        visibilityHint_->setText(sculpt?"LMB raises terrain. Shift + LMB lowers it.":
            paint?"LMB paints the selected layer. Shift + LMB erases it.":
            retopo?"LMB redistributes vertices. Shift + LMB clears the offsets.":
            "LMB cuts holes. Shift + LMB restores the surface.");
        toolForm_->setRowVisible(visibilityHint_,sculpt || paint || visibility || retopo);
        toolForm_->setRowVisible(target_,flatten);
        toolForm_->setRowVisible(clay_,sculpt);
        toolForm_->setRowVisible(noiseScale_,noise);
        toolForm_->setRowVisible(noiseMode_,noise);
        toolForm_->setRowVisible(layerTarget_,layerWeight);
        toolForm_->setRowVisible(flattenPick_,flatten);
        toolForm_->setRowVisible(flattenDirection_,flatten);
        toolForm_->setRowVisible(smoothKernel_,smooth);
        toolForm_->setRowVisible(erosionIterations_,thermal || hydraulic);
        toolForm_->setRowVisible(talus_,thermal);
        toolForm_->setRowVisible(count_,foliageScatter);
        for(auto* option:{rain_,sedimentCapacity_,evaporation_})
            toolForm_->setRowVisible(option,hydraulic);
        toolGroup_->setVisible(sculpt || paint || flatten || smooth || noise || layerWeight ||
            thermal || hydraulic || visibility || retopo || foliageScatter);
        brushForm_->setRowVisible(strength_,!visibility);
        brushGroup_->setVisible(brush);
        textureGroup_->setVisible(patterned);
        textureForm_->setRowVisible(alphaFollow_,!repeated);
        textureForm_->setRowVisible(patternTile_,repeated);
        advancedForm_->setRowVisible(clampEnabled_,heightLimits);
        advancedForm_->setRowVisible(brushClampMin_,heightLimits && clampEnabled_->isChecked());
        advancedForm_->setRowVisible(brushClampMax_,heightLimits && clampEnabled_->isChecked());
        advancedToggle_->setVisible(brush);
        advancedGroup_->setVisible(brush && advancedToggle_->isChecked());
        targetsGroup_->setVisible(tab==2 || tab==3);
        targetsGroup_->setTitle(tab==3?"Foliage Target":"Target Layers");
        targetForm_->setRowVisible(material_,tab==2);
        targetForm_->setRowVisible(species_,tab==3);
    }
    void setupEditLayers(QVBoxLayout* layout) {
        editLayers_=new QGroupBox("Edit Layers",this);
        editLayers_->setObjectName("landscapeEditLayers");
        auto* form=new QFormLayout(editLayers_);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        activeLayer_=new QComboBox(editLayers_);
        activeLayer_->setObjectName("landscapeActiveEditLayer");
        editLayerName_=new QLineEdit(editLayers_);
        editLayerName_->setMaxLength(80);
        editLayerOpacity_=makeDouble(0.,1.,1.,.05);
        editLayerOpacity_->setObjectName("landscapeLayerOpacity");
        editLayerVisible_=new QCheckBox("Visible",editLayers_);
        editLayerLocked_=new QCheckBox("Locked",editLayers_);
        editLayerVisible_->setObjectName("landscapeLayerVisible");
        editLayerLocked_->setObjectName("landscapeLayerLocked");
        auto* add=new QPushButton("Add Layer…",editLayers_);
        add->setObjectName("landscapeAddEditLayer");
        moveLayerUp_=new QPushButton("Move Up",editLayers_);
        moveLayerDown_=new QPushButton("Move Down",editLayers_);
        removeLayer_=new QPushButton("Delete Layer",editLayers_);
        layerProperties_=new QToolButton(editLayers_);
        layerProperties_->setObjectName("landscapeEditLayerProperties");
        layerProperties_->setText("Layer Properties");
        layerProperties_->setCheckable(true);
        layerProperties_->setArrowType(Qt::RightArrow);
        layerProperties_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        layerActions_=new QWidget(editLayers_);
        auto* row=new QHBoxLayout(layerActions_);
        row->setContentsMargins(0,0,0,0);
        row->addWidget(moveLayerUp_);
        row->addWidget(moveLayerDown_);
        activeLayer_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        activeLayer_->setMinimumContentsLength(12);
        form->addRow("Active layer",activeLayer_);
        form->addRow(add);
        form->addRow(layerProperties_);
        form->addRow("Name",editLayerName_);
        form->addRow("Opacity",editLayerOpacity_);
        form->addRow(editLayerVisible_);
        form->addRow(editLayerLocked_);
        form->addRow(layerActions_);
        form->addRow(removeLayer_);
        layout->addWidget(editLayers_);
        connect(layerProperties_,&QToolButton::toggled,this,[this](bool on) {
            layerProperties_->setArrowType(on?Qt::DownArrow:Qt::RightArrow);
            updateLayerPropertyRows();
        });
        connect(activeLayer_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,[this](int index) {
                    if(index>=0 && document_.edit_layer_count()) {
                        endStroke();
                        document_.select_edit_layer(std::size_t(index));
                        refreshEditLayers();
                    }
                });
        connect(add,&QPushButton::clicked,this,[this] {
            bool ok=false;
            const auto name=QInputDialog::getText(this,"New Edit Layer","Name",
                QLineEdit::Normal,QString("Layer %1").arg(document_.edit_layer_count()+1),&ok).trimmed();
            if(ok && !name.isEmpty())
                changeEditLayers([&]{document_.add_edit_layer(name.toStdString());});
        });
        const auto applyOptions=[this] {
            if(!document_.edit_layer_count())return;
            changeEditLayers([&] {
                document_.update_edit_layer(document_.active_edit_layer(),{
                    editLayerName_->text().trimmed().toStdString(),editLayerOpacity_->value(),
                    editLayerVisible_->isChecked(),editLayerLocked_->isChecked()});
            });
        };
        connect(editLayerName_,&QLineEdit::editingFinished,this,applyOptions);
        connect(editLayerOpacity_,&QDoubleSpinBox::editingFinished,this,applyOptions);
        connect(editLayerVisible_,&QCheckBox::clicked,this,applyOptions);
        connect(editLayerLocked_,&QCheckBox::clicked,this,applyOptions);
        connect(moveLayerUp_,&QPushButton::clicked,this,[this] {
            changeEditLayers([this] {
                const auto index=document_.active_edit_layer();
                document_.move_edit_layer(index,index+1);
            });
        });
        connect(moveLayerDown_,&QPushButton::clicked,this,[this] {
            changeEditLayers([this] {
                const auto index=document_.active_edit_layer();
                document_.move_edit_layer(index,index-1);
            });
        });
        connect(removeLayer_,&QPushButton::clicked,this,[this] {
            changeEditLayers([this]{document_.remove_edit_layer(document_.active_edit_layer());});
        });
        refreshEditLayers();
    }
    void changeEditLayers(std::function<void()> const& apply) {
        endStroke();
        try {
            auto previous=document_;
            apply();
            if(previous.revision()!=document_.revision()) {
                recordUndo(std::move(previous));
                refresh();
            }
        } catch(std::exception const& error) {
            QMessageBox::warning(this,"Landscape Edit Layers",error.what());
        }
        refreshEditLayers();
    }
    void refreshEditLayers() {
        QSignalBlocker block(activeLayer_);
        activeLayer_->clear();
        const auto count=document_.edit_layer_count();
        const auto active=document_.active_edit_layer();
        for(std::size_t index=0;index<count;++index) {
            const auto& layer=document_.edit_layer(index);
            auto name=QString::fromStdString(layer.name);
            if(!layer.visible)name+=" (hidden)";
            if(layer.locked)name+=" (locked)";
            activeLayer_->addItem(name);
        }
        if(!count)activeLayer_->addItem("Terrain");
        activeLayer_->setCurrentIndex(int(active));
        activeLayer_->setEnabled(count>0);
        updateLayerPropertyRows();
        moveLayerUp_->setEnabled(count>0 && active+1<count);
        moveLayerDown_->setEnabled(count>0 && active>0);
        if(count) {
            const auto& layer=document_.edit_layer(active);
            editLayerName_->setText(QString::fromStdString(layer.name));
            editLayerOpacity_->setValue(layer.opacity);
            editLayerVisible_->setChecked(layer.visible);
            editLayerLocked_->setChecked(layer.locked);
            removeLayer_->setEnabled(count>1 && !layer.locked);
        }
        refreshSplineTools();
    }
    void updateLayerPropertyRows() {
        auto* form=static_cast<QFormLayout*>(editLayers_->layout());
        const bool hasLayers=document_.edit_layer_count()>0;
        form->setRowVisible(layerProperties_,hasLayers);
        const bool expanded=hasLayers && layerProperties_->isChecked();
        for(QWidget* field:{static_cast<QWidget*>(editLayerName_),
            static_cast<QWidget*>(editLayerOpacity_),static_cast<QWidget*>(editLayerVisible_),
            static_cast<QWidget*>(editLayerLocked_),static_cast<QWidget*>(removeLayer_),
            layerActions_})
            form->setRowVisible(field,expanded);
    }
    void setupSplineTools(QVBoxLayout* layout) {
        splineTools_=new QGroupBox("Landscape Splines",this);
        splineTools_->setObjectName("landscapeSplineTools");
        auto* form=new QFormLayout(splineTools_);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        auto* hint=new QLabel("Click in the viewport to add a point. Choose Move Point to reposition it.",
                               splineTools_);
        hint->setWordWrap(true);
        splinePoints_=new QComboBox(splineTools_);
        splinePoints_->setObjectName("landscapeSplinePoints");
        splinePoints_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        splinePoints_->setMinimumContentsLength(12);
        splineWidth_=makeDouble(.05,128.,4.,.5);
        splineFalloff_=makeDouble(0.,128.,4.,.5);
        splineHeight_=makeDouble(-10000.,10000.,0.,.5);
        relocatePoint_=new QCheckBox("Move Point on Next Click",splineTools_);
        removePoint_=new QPushButton("Delete Point",splineTools_);
        auto* add=new QPushButton("New Spline",splineTools_);
        form->addRow(hint);
        form->addRow(add);
        form->addRow("Control point",splinePoints_);
        form->addRow("Half width (m)",splineWidth_);
        form->addRow("Side falloff (m)",splineFalloff_);
        form->addRow("Point height (m)",splineHeight_);
        form->addRow(relocatePoint_);
        form->addRow(removePoint_);
        layout->addWidget(splineTools_);
        connect(add,&QPushButton::clicked,this,[this] {
            applySpline({},std::nullopt);
        });
        connect(splinePoints_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,[this](int index) {
                    const auto* spline=activeSpline();
                    if(index>=0 && spline)splineHeight_->setValue(spline->points[std::size_t(index)].height);
                });
        for(auto* field:{splineWidth_,splineFalloff_,splineHeight_})
            connect(field,&QDoubleSpinBox::editingFinished,this,[this] {
                const auto* existing=activeSpline();
                if(!existing)return;
                auto spline=*existing;
                spline.half_width_m=splineWidth_->value();
                spline.falloff_m=splineFalloff_->value();
                const int index=splinePoints_->currentIndex();
                if(index>=0)spline.points[std::size_t(index)].height=splineHeight_->value();
                applySpline(std::move(spline),document_.active_edit_layer());
            });
        connect(removePoint_,&QPushButton::clicked,this,[this] {
            const auto* existing=activeSpline();
            const int index=splinePoints_->currentIndex();
            if(!existing || index<0)return;
            auto spline=*existing;
            spline.points.erase(spline.points.begin()+index);
            applySpline(std::move(spline),document_.active_edit_layer());
        });
        refreshSplineTools();
    }
    world::TerrainSpline const* activeSpline() const {
        return document_.edit_layer_count()?
            document_.edit_layer_spline(document_.active_edit_layer()):nullptr;
    }
    void refreshSplineTools() {
        if(!splineTools_)return;
        const bool active=mode_->currentData().toInt()==splineTool;
        splineTools_->setVisible(active);
        canvas_->splineOutline.clear();
        const auto* spline=activeSpline();
        const QSignalBlocker blocked(splinePoints_);
        const int selection=splinePoints_->currentIndex();
        splinePoints_->clear();
        if(spline) {
            for(std::size_t index=0;index<spline->points.size();++index) {
                const auto& p=spline->points[index];
                splinePoints_->addItem(QString("%1 · X %2, Z %3").arg(index+1)
                    .arg(p.x,0,'f',1).arg(p.z,0,'f',1));
                if(active) {
                    const auto point=base_.local_to_world(p.x,p.z);
                    canvas_->splineOutline.push_back({float(point.x),0.f,float(point.z)});
                }
            }
            splinePoints_->setCurrentIndex(
                std::clamp(selection,0,std::max(0,splinePoints_->count()-1)));
            splineWidth_->setValue(spline->half_width_m);
            splineFalloff_->setValue(spline->falloff_m);
            if(splinePoints_->currentIndex()>=0)
                splineHeight_->setValue(spline->points[std::size_t(splinePoints_->currentIndex())].height);
        }
        const bool editable=spline && !document_.edit_layer(document_.active_edit_layer()).locked;
        const bool hasPoints=editable && !spline->points.empty();
        for(auto* field:{splineWidth_,splineFalloff_})field->setEnabled(editable);
        splineHeight_->setEnabled(hasPoints);
        relocatePoint_->setEnabled(hasPoints);
        removePoint_->setEnabled(hasPoints);
        canvas_->update();
    }
    void applySpline(world::TerrainSpline spline,std::optional<std::size_t> layer) {
        changeEditLayers([&] {
            document_.edit_spline("Spline",layer,std::move(spline),rawHeightSampler(base_));
        });
    }
    void splineAt(double x,double z,double height) {
        if(splineClicked_)return;
        splineClicked_=true;
        const auto* existing=activeSpline();
        auto spline=existing?*existing:world::TerrainSpline{};
        const int selected=splinePoints_->currentIndex();
        if(relocatePoint_->isChecked() && selected>=0 &&
           std::size_t(selected)<spline.points.size()) {
            auto& point=spline.points[std::size_t(selected)];
            point.x=x;
            point.z=z;
            relocatePoint_->setChecked(false);
        } else {
            spline.points.push_back({x,z,height});
        }
        applySpline(std::move(spline),existing?
            std::optional<std::size_t>{document_.active_edit_layer()}:std::nullopt);
    }
    void setupRegionTools(QVBoxLayout* layout) {
        regionTools_=new QGroupBox("Height Region",this);
        regionTools_->setObjectName("landscapeHeightRegion");
        auto* form=new QFormLayout(regionTools_);
        auto* help=new QLabel("Click two corners of a region in the viewport.",regionTools_);
        help->setWordWrap(true);
        regionCopy_=new QPushButton("Copy Heights",regionTools_);
        regionPaste_=new QPushButton("Paste at Next Click",regionTools_);
        regionMirror_=new QPushButton("Apply Mirror",regionTools_);
        regionCopy_->setObjectName("landscapeCopyHeights");
        regionPaste_->setObjectName("landscapePasteHeights");
        regionMirror_->setObjectName("landscapeMirrorHeights");
        auto* reset=new QPushButton("Clear Region",regionTools_);
        mirrorDirection_=new QComboBox(regionTools_);
        mirrorDirection_->addItems({"X: Low to High","X: High to Low",
                                    "Z: Low to High","Z: High to Low"});
        form->addRow(help);
        form->addRow(regionCopy_);
        form->addRow(regionPaste_);
        form->addRow("Mirror direction",mirrorDirection_);
        form->addRow(regionMirror_);
        form->addRow(reset);
        layout->addWidget(regionTools_);
        connect(regionCopy_,&QPushButton::clicked,this,[this] {
            if(!selectedRegion_)return;
            try {
                const auto& region=*selectedRegion_;
                heightClipboard_=document_.copy_height_region(region.min_x,region.min_z,
                    region.min_x+(region.width-1)*region.spacing_m,
                    region.min_z+(region.height-1)*region.spacing_m,rawHeightSampler(base_));
                setStatus(QString("Copied %1 × %2 height samples")
                    .arg(region.width).arg(region.height));
                updateRegionOutline();
            } catch(std::exception const& error) {
                setStatus(QString::fromUtf8(error.what()));
            }
        });
        connect(regionPaste_,&QPushButton::clicked,this,[this] {
            placeClipboard_=true;
            setStatus("Click where to center the copied heights");
        });
        connect(regionMirror_,&QPushButton::clicked,this,[this]{mirrorRegion();});
        connect(reset,&QPushButton::clicked,this,[this] {
            regionAnchor_.reset();
            selectedRegion_.reset();
            placeClipboard_=false;
            updateRegionOutline();
        });
    }
    bool usingRegionTool() const {
        const auto tool=mode_->currentData().toInt();
        return tool==regionTool || tool==mirrorTool;
    }
    void updateRegionOutline() {
        if(!regionTools_)return;
        const bool active=usingRegionTool();
        const bool mirror=mode_->currentData().toInt()==mirrorTool;
        regionTools_->setVisible(active);
        regionCopy_->setVisible(!mirror);
        regionPaste_->setVisible(!mirror);
        regionCopy_->setEnabled(selectedRegion_.has_value());
        regionPaste_->setEnabled(heightClipboard_.has_value());
        regionMirror_->setVisible(mirror);
        regionMirror_->setEnabled(selectedRegion_.has_value());
        auto* form=static_cast<QFormLayout*>(regionTools_->layout());
        form->setRowVisible(mirrorDirection_,mirror);
        std::optional<LandscapeCorners> outline;
        if(active && selectedRegion_) {
            const auto& region=*selectedRegion_;
            const auto corner=[&](double x,double z) {
                const auto point=base_.local_to_world(x,z);
                return Vector3{float(point.x),0.f,float(point.z)};
            };
            const double x0=region.min_x,z0=region.min_z;
            const double x1=x0+(region.width-1)*region.spacing_m;
            const double z1=z0+(region.height-1)*region.spacing_m;
            outline=LandscapeCorners{corner(x0,z0),corner(x1,z0),corner(x1,z1),corner(x0,z1)};
        }
        refreshSplineTools();
        canvas_->regionOutline=outline;
        canvas_->update();
        if(viewport_ && viewportEditing_)
            viewport_->setTerrainRegionOutline(outline,active || mode_->currentData().toInt()==splineTool);
    }
    void selectRegionAt(double x,double z) {
        if(regionClicked_)return;
        regionClicked_=true;
        try {
            if(placeClipboard_ && heightClipboard_) {
                placeClipboard_=false;
                const auto& region=*heightClipboard_;
                stampRegion(region,x-(region.width-1)*region.spacing_m*.5,
                                   z-(region.height-1)*region.spacing_m*.5);
                return;
            }
            if(!regionAnchor_) {
                regionAnchor_={{x,z}};
                selectedRegion_.reset();
                setStatus("Click the opposite corner of the region");
            } else {
                if(std::hypot(x-regionAnchor_->first,z-regionAnchor_->second)<minimumBrushRadius()*.5)
                    return;
                auto region=document_.copy_height_region(regionAnchor_->first,regionAnchor_->second,
                    x,z,rawHeightSampler(base_));
                if(region.width<2 || region.height<2)
                    throw std::invalid_argument("Select a region at least two samples wide on each axis");
                selectedRegion_=std::move(region);
                regionAnchor_.reset();
                setStatus(QString("Region: %1 × %2 height samples")
                    .arg(selectedRegion_->width).arg(selectedRegion_->height));
            }
        } catch(std::exception const& error) {
            setStatus(QString::fromUtf8(error.what()));
        }
        updateRegionOutline();
    }
    void stampRegion(world::TerrainHeightRegion const& region,double x,double z) {
        auto previous=document_;
        document_.paste_height_region(region,x,z,rawHeightSampler(base_));
        if(previous.revision()!=document_.revision())
            recordUndo(std::move(previous));
        refresh();
    }
    void mirrorRegion() {
        if(!selectedRegion_)return;
        try {
            const auto& bounds=*selectedRegion_;
            auto region=document_.copy_height_region(bounds.min_x,bounds.min_z,
                bounds.min_x+(bounds.width-1)*bounds.spacing_m,
                bounds.min_z+(bounds.height-1)*bounds.spacing_m,rawHeightSampler(base_));
            const auto direction=mirrorDirection_->currentIndex();
            const bool alongX=direction<2;
            const bool lowToHigh=direction%2==0;
            const auto length=alongX?region.width:region.height;
            for(std::uint32_t z=0;z<region.height;++z)
            for(std::uint32_t x=0;x<region.width;++x) {
                const auto offset=alongX?x:z;
                const auto opposite=length-1-offset;
                if(lowToHigh?offset<=opposite:offset>=opposite)continue;
                const auto source=alongX?z*region.width+opposite:opposite*region.width+x;
                region.heights[z*region.width+x]=region.heights[source];
            }
            stampRegion(region,region.min_x,region.min_z);
        } catch(std::exception const& error) {
            setStatus(QString::fromUtf8(error.what()));
        }
    }
    double minimumBrushRadius() const {
        return std::max(1.,config_.width_m/config_.quads_per_axis);
    }
    void setupHeightmapTools(QVBoxLayout* layout) {
        heightmapTools_=new QGroupBox("Import / Export Heightmap",this);
        heightmapTools_->setObjectName("landscapeHeightmapTools");
        auto* form=new QFormLayout(heightmapTools_);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        heightmapSize_=new QLabel(heightmapTools_);
        heightmapMin_=makeHeightLimit(landscape::minDefaultHeight);
        heightmapMax_=makeHeightLimit(landscape::maxDefaultHeight);
        heightmapFlip_=new QCheckBox("Flip image rows",heightmapTools_);
        heightmapResample_=new QCheckBox("Resample to fit Landscape",heightmapTools_);
        auto* importButton=new QPushButton("Import heightmap…",heightmapTools_);
        auto* exportButton=new QPushButton("Export heightmap…",heightmapTools_);
        importButton->setObjectName("landscapeImportR16");
        exportButton->setObjectName("landscapeExportR16");
        form->addRow("Landscape resolution",heightmapSize_);
        form->addRow("Minimum height (m)",heightmapMin_);
        form->addRow("Maximum height (m)",heightmapMax_);
        form->addRow(heightmapFlip_);
        form->addRow(heightmapResample_);
        form->addRow(importButton);
        form->addRow(exportButton);
        layout->addWidget(heightmapTools_);
        connect(importButton,&QPushButton::clicked,this,[this]{importHeightmap();});
        connect(exportButton,&QPushButton::clicked,this,[this]{exportHeightmap();});
    }
    QDoubleSpinBox* makeHeightLimit(double value) {
        auto* field=makeDouble(-10000.,10000.,value,1.);
        field->setDecimals(7);
        field->setValue(value);
        return field;
    }
    static QString resolutionText(QSize size) {
        return QString("%1 × %2 samples").arg(size.width()).arg(size.height());
    }
    static std::function<double(double,double)> rawHeightSampler(TerrainProvider const& provider) {
        return [&provider](double x,double z) {
            const auto point=provider.local_to_world(x,z);
            return provider.height(point.x,point.z)-provider.config().origin_y;
        };
    }
    void importHeightmap() {
        if(!config_.finite)return;
        const auto path=QFileDialog::getOpenFileName(this,"Import Heightmap",
            {},landscape::importFilter);
        if(path.isEmpty())return;
        try {
            const auto size=landscape::heightmapSize(config_);
            auto map=landscape::fitHeightmap(landscape::readHeightmap(path,size),size,
                heightmapResample_->isChecked(),heightmapFlip_->isChecked());
            auto previous=document_;
            document_.import_heightmap_r16(map.samples,heightmapMin_->value(),
                heightmapMax_->value(),rawHeightSampler(base_));
            if(previous.revision()!=document_.revision())recordUndo(std::move(previous));
            refresh();
        } catch(std::exception const& error) {
            QMessageBox::warning(this,"Landscape Heightmap Import",error.what());
        }
    }
    void exportHeightmap() {
        if(!config_.finite)return;
        QString selectedFilter;
        auto path=QFileDialog::getSaveFileName(this,"Export Heightmap",{},
            landscape::exportFilter,&selectedFilter);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty())
            path+=selectedFilter.startsWith("16-bit raw")?".r16":".png";
        const auto suffix=QFileInfo(path).suffix().toLower();
        try {
            if(suffix!="r16" && suffix!="png")
                throw std::invalid_argument("Choose the .png or .r16 file extension");
            landscape::Heightmap map{landscape::heightmapSize(config_),
                document_.export_heightmap_r16(heightmapMin_->value(),
                    heightmapMax_->value(),rawHeightSampler(base_))};
            landscape::writeHeightmap(path,std::move(map),heightmapFlip_->isChecked());
        } catch(std::exception const& error) {
            QMessageBox::warning(this,"Landscape Heightmap Export",error.what());
        }
    }
    void setupComponentTools(QVBoxLayout* layout) {
        componentTools_=new QGroupBox("Landscape Components",this);
        componentTools_->setObjectName("landscapeComponentTools");
        auto* form=new QFormLayout(componentTools_);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        manageAction_=new QComboBox(componentTools_);
        manageAction_->setObjectName("landscapeComponentAction");
        manageAction_->addItems({"Select component","Add / Restore component",
                                  "Delete component"});
        managedCellLabel_=new QLabel(
            "Select a component in the map or click on the terrain.",componentTools_);
        managedCellLabel_->setWordWrap(true);
        form->addRow("Action",manageAction_);
        form->addRow(managedCellLabel_);
        layout->addWidget(componentTools_);
        connect(manageAction_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,[this](int action) {
                    const char* const instructions[]={
                        "Click a component to select it.",
                        "Click a deleted component to restore it.",
                        "Click an active component to delete it."};
                    managedCellLabel_->setText(instructions[action]);
                });
    }
    bool creatingLandscape() const {
        return landCreate_ && landCreate_->isEnabled();
    }
    bool hasEditableTarget() const {
        return hasExistingTerrain_ || !on_create_;
    }
    void updateTargetAvailability() {
        const bool ready=hasEditableTarget();
        for(int tab=1;tab<modeTabs_->count();++tab)
            modeTabs_->setTabEnabled(tab,ready);
        if(focusTerrain_)focusTerrain_->setEnabled(ready);
        overviewToggle_->setEnabled(ready);
        saveButton_->setEnabled(ready);
    }
    bool usingBrushTool() const {
        return hasEditableTarget() && modeTabs_->currentIndex()>0 &&
            mode_->currentIndex()>=0 && !usingRegionTool();
    }
    void setEditorMode(int tab) {
        const QSignalBlocker block(mode_);
        mode_->clear();
        const auto add=[this](char const* title,TerrainBrushMode value) {
            mode_->addItem(terrainIcon(value),title,int(value));
        };
        switch(tab) {
        case 0:
            if(creatingLandscape())mode_->addItem("New Landscape",createTool);
            if(hasEditableTarget()) {
                if(config_.finite) {
                    mode_->addItem("Components",componentTool);
                    mode_->addItem("Import / Export",heightmapTool);
                }
                mode_->addItem("Splines",splineTool);
            }
            break;
        case 1:
            add("Sculpt",TerrainBrushMode::Raise);
            add("Smooth",TerrainBrushMode::Smooth);
            add("Flatten",TerrainBrushMode::Flatten);
            add("Ramp (two-click)",TerrainBrushMode::Ramp);
            add("Noise",TerrainBrushMode::Noise);
            add("Erase sculpt deltas",TerrainBrushMode::Erase);
            mode_->insertSeparator(mode_->count());
            add("Erosion (thermal)",TerrainBrushMode::Erosion);
            add("Erosion (hydraulic)",TerrainBrushMode::HydraulicErosion);
            add("Retopologize",TerrainBrushMode::Retopologize);
            add("Visibility",TerrainBrushMode::Visibility);
            mode_->insertSeparator(mode_->count());
            mode_->addItem("Region Copy / Paste",regionTool);
            mode_->addItem("Mirror",mirrorTool);
            break;
        case 2:
            add("Paint",TerrainBrushMode::Paint);
            add("Smooth",TerrainBrushMode::PaintSmooth);
            add("Flatten",TerrainBrushMode::PaintFlatten);
            add("Noise",TerrainBrushMode::PaintNoise);
            break;
        case 3:
            add("Scatter foliage",TerrainBrushMode::FoliageScatter);
            add("Erase foliage",TerrainBrushMode::FoliageErase);
            break;
        default:throw std::invalid_argument("Unknown Landscape authoring mode");
        }
        mode_->setCurrentIndex(std::max(0,mode_->findData(rememberedTools_[std::size_t(tab)])));
        toolSelector_->setVisible(mode_->count()>1);
        activateTool();
    }
    void activateTool() {
        endStroke();
        setStatus({});
        const int tab=modeTabs_->currentIndex();
        const auto tool=mode_->currentData().toInt();
        const bool spline=tool==splineTool;
        canvas_->manageMode=tab==0 && !spline;
        rampAnchor_.reset();
        regionAnchor_.reset();
        placeClipboard_=false;
        flattenCaptured_=false;
        if(createGroup_)createGroup_->setVisible(tool==createTool);
        componentTools_->setVisible(tool==componentTool);
        heightmapTools_->setVisible(tool==heightmapTool);
        if(tool==heightmapTool)
            heightmapSize_->setText(resolutionText(landscape::heightmapSize(config_)));
        editLayers_->setVisible(spline || tab==1 || tab==2);
        if(viewport_ && viewportEditing_) {
            if(tool!=createTool)viewport_->clearLandscapePlacementPreview();
            bindViewport();
            if(tool==createTool)updatePlacementPreview();
        }
        updateBrushRows();
        updateRegionOutline();
        canvas_->update();
    }
    void manageAt(double worldX,double worldZ) {
        if(!config_.finite || config_.components_x==0 ||
           config_.components_z==0)return;
        auto const local=base_.world_to_local(worldX,worldZ);
        auto const key=world::ChunkKey{
            std::int32_t(std::floor(local.x/config_.width_m+
                config_.components_x*.5)),
            std::int32_t(std::floor(local.z/config_.width_m+
                config_.components_z*.5))};
        if(key.x<0||key.z<0||std::uint32_t(key.x)>=config_.components_x||
           std::uint32_t(key.z)>=config_.components_z)return;
        selectedCell_=key;
        canvas_->selectedComponent=key;
        if(managedCellLabel_)
            managedCellLabel_->setText(QString("Component (%1, %2): %3")
                .arg(key.x).arg(key.z)
                .arg(document_.component_enabled(key)?"Active":"Deleted"));
        if(manageAction_->currentIndex()!=0)applyComponentAction(key);
        canvas_->update();
    }
    void applyComponentAction(world::ChunkKey key) {
        int const action=manageAction_?manageAction_->currentIndex():0;
        if(action==0)return;
        bool const enabled=action==1;
        try {
            if(document_.component_enabled(key)==enabled)return;
            auto previous=document_;
            document_.set_component_enabled(key,enabled);
            recordUndo(std::move(previous));
            if(managedCellLabel_)
                managedCellLabel_->setText(QString("Component (%1, %2): %3")
                    .arg(key.x).arg(key.z).arg(enabled?"Active":"Deleted"));
            refresh();
        } catch(std::exception const& e) {
            QMessageBox::warning(this,"Landscape Manage",e.what());
        }
    }
    void setupManage(QVBoxLayout* layout,double x,double z) {
        auto* group=new QGroupBox("New Landscape",this);
        auto* form=new QFormLayout(group);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setVerticalSpacing(docked_?5:8);
        landName_=new QLineEdit("Landscape",group);
        landName_->setObjectName("landscapeName");
        landCountX_=new QSpinBox(group);
        landCountX_->setObjectName("landscapeComponentsX");
        landCountX_->setRange(1,64);landCountX_->setValue(8);
        landCountZ_=new QSpinBox(group);
        landCountZ_->setObjectName("landscapeComponentsZ");
        landCountZ_->setRange(1,64);landCountZ_->setValue(8);
        auto* counts=new QWidget(group);
        auto* countsRow=new QHBoxLayout(counts);
        countsRow->setContentsMargins(0,0,0,0);
        countsRow->addWidget(landCountX_);countsRow->addWidget(new QLabel("x",group));
        countsRow->addWidget(landCountZ_);
        landWidth_=makeDouble(8,1024,config_.width_m,8);
        landQuads_=new QComboBox(group);
        landQuads_->setObjectName("landscapeComponentResolution");
        for(auto v:{8,16,32,64,128})
            landQuads_->addItem(QString::number(v),v);
        landQuads_->setCurrentIndex(std::max(0,landQuads_->findData(int(config_.quads_per_axis))));
        landSections_=new QComboBox(group);
        landSections_->setObjectName("landscapeSectionsPerComponent");
        landSections_->addItem("1 × 1",1);
        landSections_->addItem("2 × 2",2);
        landSections_->setCurrentIndex(landSections_->findData(int(config_.sections_per_axis)));
        landSource_=new QComboBox(group);
        landSource_->setObjectName("landscapeHeightSource");
        landSource_->addItems({"Create New","Import from File","Procedural"});
        landEnableLayers_=new QCheckBox("Enable Edit Layers",group);
        landEnableLayers_->setObjectName("landscapeEnableEditLayers");
        landFile_=new QLineEdit(group);
        landFile_->setObjectName("landscapeHeightmapFile");
        landFile_->setPlaceholderText("PNG, R8, R16 or RAW");
        auto* chooseHeightmap=new QPushButton("Browse…",group);
        auto* fileRow=new QWidget(group);
        auto* fileLayout=new QHBoxLayout(fileRow);
        fileLayout->setContentsMargins(0,0,0,0);
        fileLayout->addWidget(landFile_,1);
        fileLayout->addWidget(chooseHeightmap);
        landMin_=makeHeightLimit(landscape::minDefaultHeight);
        landMax_=makeHeightLimit(landscape::maxDefaultHeight);
        landFlip_=new QCheckBox("Flip image rows",group);
        landResample_=new QCheckBox("Resample to fit Landscape",group);
        landResample_->setObjectName("landscapeResampleHeightmap");
        landResolution_=new QLabel(group);
        landResolution_->setObjectName("landscapeOverallResolution");
        landMaterial_=new QLineEdit(group);
        auto mat=document_.materials()[0];
        if(mat.empty())mat=configuration_.get<std::string>(
            "material","materials/rustsea.ymat@ground_dry");
        landMaterial_->setText(QString::fromStdString(mat));
        landX_=makeDouble(-9.e6,9.e6,x,8);
        landY_=makeDouble(-10000,10000,0,1);
        landZ_=makeDouble(-9.e6,9.e6,z,8);
        landYaw_=makeDouble(-360,360,0,5);
        form->addRow("Source",landSource_);
        form->addRow("Heightmap file",fileRow);
        form->addRow("Minimum height (m)",landMin_);
        form->addRow("Maximum height (m)",landMax_);
        form->addRow(landFlip_);
        form->addRow(landResample_);
        form->addRow("Entity name",landName_);
        form->addRow("Material (YMAT)",landMaterial_);
        form->addRow(landEnableLayers_);
        landCountX_->setAccessibleName("Component count X");
        landCountZ_->setAccessibleName("Component count Z");
        form->addRow("Components X / Z",counts);
        form->addRow("Component width (m)",landWidth_);
        form->addRow("Component resolution (quads)",landQuads_);
        form->addRow("Sections per component",landSections_);
        form->addRow("Overall resolution",landResolution_);
        landResolution_->setWordWrap(true);
        auto* placementToggle=new QToolButton(group);
        placementToggle->setObjectName("landscapePlacementSettings");
        placementToggle->setText("Placement");
        placementToggle->setCheckable(true);
        placementToggle->setArrowType(Qt::RightArrow);
        placementToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        auto* placement=new QWidget(group);
        auto* placementForm=makeForm(placement);
        placementForm->setContentsMargins(0,0,0,0);
        placementForm->addRow("Location X (m)",landX_);
        placementForm->addRow("Location Y (m)",landY_);
        placementForm->addRow("Location Z (m)",landZ_);
        placementForm->addRow("Yaw (degrees)",landYaw_);
        form->addRow(placementToggle);
        form->addRow(placement);
        form->setRowVisible(placement,false);
        connect(placementToggle,&QToolButton::toggled,this,[form,placement,placementToggle](bool on) {
            placementToggle->setArrowType(on?Qt::DownArrow:Qt::RightArrow);
            form->setRowVisible(placement,on);
        });
        landCreate_=new QPushButton("Create Landscape",group);
        landCreate_->setObjectName("createLandscapeEntityButton");
        form->addRow(landCreate_);
        createGroup_=group;
        layout->addWidget(group);
        auto changed=[this] {
            landResolution_->setText(resolutionText(creationResolution())+
                QString(" · %1 components").arg(landCountX_->value()*landCountZ_->value()));
            updatePlacementPreview();
        };
        const auto updateSource=[this,form,fileRow] {
            const bool importing=landSource_->currentIndex()==1;
            for(QWidget* field:{fileRow,static_cast<QWidget*>(landMin_),
                static_cast<QWidget*>(landMax_),static_cast<QWidget*>(landFlip_),
                static_cast<QWidget*>(landResample_)})
                form->setRowVisible(field,importing);
            landCreate_->setText(importing?"Import Landscape":"Create Landscape");
        };
        connect(landSource_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,updateSource);
        connect(landQuads_,QOverload<int>::of(&QComboBox::currentIndexChanged),
                this,changed);
        connect(chooseHeightmap,&QPushButton::clicked,this,[this] {
            const auto path=QFileDialog::getOpenFileName(this,"Choose Heightmap",{},
                landscape::importFilter);
            if(path.isEmpty())return;
            landFile_->setText(path);
            try {
                const auto source=landscape::readHeightmap(path,creationResolution()).size;
                const int quads=landQuads_->currentData().toInt();
                int cols=std::clamp(int(std::lround(double(source.width()-1)/quads)),1,64);
                int rows=std::clamp(int(std::lround(double(source.height()-1)/quads)),1,64);
                while(std::int64_t(cols*quads+1)*(rows*quads+1)>landscape::maxHeightmapSamples) {
                    if(cols>1 && (rows==1 || double(cols)/source.width()>double(rows)/source.height()))--cols;
                    else --rows;
                }
                landCountX_->setValue(cols);
                landCountZ_->setValue(rows);
                landResample_->setChecked(source!=creationResolution());
                setStatus("Source: "+resolutionText(source));
            } catch(std::exception const& error) {
                setStatus(QString::fromUtf8(error.what()));
                }
        });
        connect(landCountX_,QOverload<int>::of(&QSpinBox::valueChanged),
                this,[changed](int){changed();});
        connect(landCountZ_,QOverload<int>::of(&QSpinBox::valueChanged),
                this,[changed](int){changed();});
        for(auto* field:{landWidth_,landX_,landY_,landZ_,landYaw_})
            connect(field,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                    this,[changed](double){changed();});
        connect(landCreate_,&QPushButton::clicked,this,[this]{createLandscape();});
        updateSource();
        landResolution_->setText(resolutionText(creationResolution())+
            QString(" · %1 components").arg(landCountX_->value()*landCountZ_->value()));
    }
    QSize creationResolution() const {
        const int quads=landQuads_->currentData().toInt();
        return {landCountX_->value()*quads+1,landCountZ_->value()*quads+1};
    }
    void updatePlacementPreview() {
        if(!viewport_ || !viewportEditing_ || !creatingLandscape() ||
           mode_->currentData().toInt()!=createTool)return;
        auto const center=Vector3{float(landX_->value()),float(landY_->value()),
                                  float(landZ_->value())};
        auto onPlace=[this](Vector3 position) {
            if(!landX_||!landZ_)return;
            QSignalBlocker blockX(landX_),blockZ(landZ_);
            landX_->setValue(position.x);landZ_->setValue(position.z);
            updatePlacementPreview();
        };
        viewport_->setLandscapePlacementPreview(
            center,float(landYaw_->value()),
            landWidth_->value()*landCountX_->value(),
            landWidth_->value()*landCountZ_->value(),std::move(onPlace));
    }
    void createLandscape() {
        if(!on_create_)return;
        try {
            auto name=landName_->text().trimmed().toStdString();
            if(name.empty()||name.size()>80)
                throw std::invalid_argument("Landscape name must be 1..80 characters");
            std::string slug;
            for(unsigned char ch:name) {
                if(std::isalnum(ch) && ch<128)
                    slug+=char(std::tolower(ch));
                else if((ch==' '||ch=='_'||ch=='-') && !slug.empty() &&
                        slug.back()!='_')
                    slug+='_';
            }
            if(slug.empty()||slug.size()>80)
                throw std::invalid_argument("Landscape name needs ASCII characters for asset path");
            LandscapeCreateRequest request;
            request.name=std::move(name);
            request.position={float(landX_->value()),float(landY_->value()),
                              float(landZ_->value())};
            request.yaw_degrees=float(landYaw_->value());
            request.definition.components_x=std::uint32_t(landCountX_->value());
            request.definition.components_z=std::uint32_t(landCountZ_->value());
            request.definition.asset="assets/streaming/landscapes/"+slug+".nterrain.xml";
            request.definition.material=landMaterial_->text().trimmed().toStdString();
            request.definition.terrain=config_;
            request.definition.terrain.finite=true;
            request.definition.terrain.components_x=request.definition.components_x;
            request.definition.terrain.components_z=request.definition.components_z;
            request.definition.terrain.origin_x=request.position.x;
            request.definition.terrain.origin_y=request.position.y;
            request.definition.terrain.origin_z=request.position.z;
            request.definition.terrain.yaw_degrees=request.yaw_degrees;
            request.definition.terrain.width_m=landWidth_->value();
            request.definition.terrain.quads_per_axis=
                std::uint32_t(landQuads_->currentData().toInt());
            request.definition.terrain.sections_per_axis=
                std::uint32_t(landSections_->currentData().toInt());
            request.definition.terrain.collision_quads=
                std::min<std::uint32_t>(16,request.definition.terrain.quads_per_axis);
            request.definition.terrain.max_lod=3;
            const auto sectionQuads=request.definition.terrain.quads_per_axis/
                                    request.definition.terrain.sections_per_axis;
            while((sectionQuads>>request.definition.terrain.max_lod)<2)
                --request.definition.terrain.max_lod;
            const bool importing=landSource_->currentIndex()==1;
            if(landSource_->currentIndex()!=2) {
                request.definition.terrain.vertical_scale_m=0.;
                request.definition.terrain.base_height_m=0.;
            } else if(request.definition.terrain.vertical_scale_m==0.) {
                request.definition.terrain.vertical_scale_m=9.;
            }
            world::validate_landscape(request.definition);
            auto const path=project_/request.definition.asset;
            if(fs::exists(path))
                throw std::runtime_error(
                    "Landscape asset already exists. Choose a different entity name.");
            TerrainEditDocument newDocument(request.definition.terrain);
            newDocument.set_material(0,request.definition.material);
            if(importing) {
                const auto size=landscape::heightmapSize(request.definition.terrain);
                const auto map=landscape::fitHeightmap(
                    landscape::readHeightmap(landFile_->text().trimmed(),size),size,
                    landResample_->isChecked(),landFlip_->isChecked());
                const TerrainProvider newBase(request.definition.terrain);
                newDocument.import_heightmap_r16(map.samples,landMin_->value(),
                    landMax_->value(),rawHeightSampler(newBase));
            }
            if(landEnableLayers_->isChecked())newDocument.add_edit_layer("Sculpt");
            fs::create_directories(path.parent_path());
            newDocument.save(path);
            // The existing Editor Commands service atomically creates the
            // Scene V3 actor and its world.landscape component. No local
            // alternate scene model or bespoke undo transaction.
            if(!on_create_(request)) {
                std::error_code cleanupError;
                fs::remove(path,cleanupError);
                if(cleanupError)
                    throw std::runtime_error("Scene entity creation failed and its new terrain file could not be removed.");
                throw std::runtime_error("Scene entity creation failed.");
            }
            hasExistingTerrain_=true;
            landCreate_->setEnabled(false);
            config_=request.definition.terrain;
            radius_->setMinimum(minimumBrushRadius());
            base_=TerrainProvider(config_);
            document_=std::move(newDocument);
            refreshEditLayers();
            reference_=request.definition.asset;
            asset_path_=path;
            undo_.clear();redo_.clear();
            followEntity_=request.name;
            landscapeName_->setText(QString::fromStdString(request.name));
            landscapeName_->show();
            updateHistoryActions();
            // Preserve existing project-side player terrain bootstrap for now.
            // The Scene V3 component is the identity/placement authority.
            refreshReferences();refresh();
            updateTargetAvailability();
            rememberedTools_[0]=componentTool;
            modeTabs_->setCurrentIndex(1);
            if(save(false))setStatus("Landscape created. Save the scene with Ctrl+S.");
            else setStatus("Landscape created. Retry saving the terrain asset.");
        } catch(std::exception const& e) {
            QMessageBox::warning(this,"Create Landscape",e.what());
        }
    }
    QIcon terrainIcon(TerrainBrushMode mode) const {
        const char* asset=nullptr;
        switch(mode) {
        case TerrainBrushMode::Raise:asset="raise.png";break;
        case TerrainBrushMode::PaintFlatten:
        case TerrainBrushMode::Flatten:asset="flatten.png";break;
        case TerrainBrushMode::PaintSmooth:
        case TerrainBrushMode::Smooth:asset="smooth.png";break;
        case TerrainBrushMode::PaintNoise:
        case TerrainBrushMode::Noise:asset="noise.png";break;
        case TerrainBrushMode::Retopologize:return style()->standardIcon(QStyle::SP_BrowserReload);
        case TerrainBrushMode::Visibility:return style()->standardIcon(QStyle::SP_DialogNoButton);
        case TerrainBrushMode::Erase:
        case TerrainBrushMode::FoliageErase:return style()->standardIcon(QStyle::SP_DialogResetButton);
        default:return {};
        }
        const auto packed=QString(":/northstar/icons/terrain/%1").arg(QString::fromLatin1(asset));
        if(QFileInfo::exists(packed))return QIcon(packed);
        fs::path source=fs::path(__FILE__).parent_path().parent_path().parent_path()/
            "resources/icons/terrain"/asset;
        if(!fs::exists(source))
            source=fs::path(QCoreApplication::applicationDirPath().toStdString())/
                "icons/terrain"/asset;
        if(!fs::is_regular_file(source))
            return style()->standardIcon(QStyle::SP_FileDialogDetailedView);
        return QIcon(QString::fromStdString(source.string()));
    }
    void deactivateViewport() {
        if(!viewport_ || !viewportEditing_)return;
        viewportEditing_=false;
        viewport_->clearTerrainBrush();
        viewport_->clearLandscapePlacementPreview();
    }
    void bindViewport() {
        if(!viewport_ || !viewportEditing_)return;
        const int tool=mode_->currentData().toInt();
        if(!hasEditableTarget() || tool==heightmapTool || tool==createTool) {
            viewport_->clearTerrainBrush();
            return;
        }
        viewport_->setTerrainBrush(
            [this](double x,double z){
                auto local=base_.world_to_local(x,z);
                return base_.height(x,z)+document_.height_delta(local.x,local.z);
            },
            [this](double x,double z){
                if(canvas_->manageMode) {
                    if(mode_->currentData().toInt()==componentTool)manageAt(x,z);
                } else paintAt(x,z,subtractStroke_);
            },
            radius_->value(),
            [this]{if(!canvas_->manageMode)beginStroke();},
            [this]{endStroke();},
            falloffWidth_->value()/100.,
            [this](double pressure) {
                tablet_pressure_=std::clamp(pressure,0.,1.);
            },
            [this](bool subtract) { subtractStroke_=subtract; });
    }
    QDoubleSpinBox* makeDouble(double min,double max,double value,double step) {
        auto* field=new QDoubleSpinBox(this);
        field->setRange(min,max);field->setDecimals(3);
        field->setSingleStep(step);field->setValue(value);
        return field;
    }
    void beginStroke() {
        if(strokeBefore_)return;
        rampCanComplete_=rampAnchor_.has_value();
        rampCompleted_=false;
        flattenCaptured_=false;
        lastStamp_.reset();
        stampAngle_=0.;
        regionClicked_=false;
        splineClicked_=false;
        if(!usingRegionTool() && mode_->currentData().toInt()!=splineTool)
            strokeBefore_=document_;
    }
    void endStroke() {
        if(!strokeBefore_)return;
        if(strokeBefore_->revision()!=document_.revision())
            recordUndo(std::move(*strokeBefore_));
        strokeBefore_.reset();
    }
    void recordUndo(TerrainEditDocument previous) {
        if(undo_.size()==32)undo_.erase(undo_.begin());
        undo_.push_back(std::move(previous));
        redo_.clear();
        updateHistoryActions();
    }
    void updateHistoryActions() {
        undoButton_->setEnabled(!undo_.empty());
        redoButton_->setEnabled(!redo_.empty());
    }
    void setStatus(QString const& message) {
        label_->setText(message);
        label_->setToolTip(message);
        label_->setVisible(!message.isEmpty());
    }
    void changeHistory(bool redo) {
        endStroke();
        auto& source=redo?redo_:undo_;
        auto& destination=redo?undo_:redo_;
        if(source.empty())return;
        destination.push_back(std::move(document_));
        document_=std::move(source.back());
        source.pop_back();
        updateHistoryActions();
        refreshEditLayers();
        refreshReferences();
        refresh();
    }
    void refreshReferences() {
        auto const slot=std::size_t(layer_->currentIndex());
        material_->setText(QString::fromStdString(document_.materials().at(slot)));
        species_->setText(QString::fromStdString(document_.foliage_species().at(slot)));
    }
    void updateReference(bool foliage) {
        try {
            const auto slot=std::uint32_t(layer_->currentIndex());
            const auto ref=foliage?species_->text().trimmed().toStdString():
                material_->text().trimmed().toStdString();
            auto const& current=foliage?document_.foliage_species():document_.materials();
            if(current[slot]==ref)return;
            auto previous=document_;
            if(foliage)document_.set_foliage_species(slot,ref);
            else document_.set_material(slot,ref);
            recordUndo(std::move(previous));
            refresh();
        } catch(std::exception const& e) {
            QMessageBox::warning(this,"Terrain reference",e.what());
            refreshReferences();
        }
    }
    void paintAt(double x,double z,bool subtract) {
        auto local=base_.world_to_local(x,z);
        if(mode_->currentData().toInt()==splineTool) {
            splineAt(local.x,local.z,base_.height(x,z)-config_.origin_y+
                document_.height_delta(local.x,local.z));
            return;
        }
        if(usingRegionTool()) {
            selectRegionAt(local.x,local.z);
            return;
        }
        TerrainBrush brush;
        brush.mode=TerrainBrushMode(mode_->currentData().toInt());
        if(brush.mode==TerrainBrushMode::Ramp) {
            if(!rampAnchor_) {
                rampAnchor_={{local.x,local.z}};
                setStatus("Ramp: first point selected; click second endpoint");
                return;
            }
            if(!rampCanComplete_ || rampCompleted_)return;
            brush.x=rampAnchor_->first;
            brush.z=rampAnchor_->second;
            brush.end_x=local.x;
            brush.end_z=local.z;
            rampCompleted_=true;
        } else {
            brush.x=local.x;brush.z=local.z;
        }
        brush.radius_m=radius_->value();
        brush.strength=brush.mode==TerrainBrushMode::Visibility?1.:strength_->value();
        if(brush.mode==TerrainBrushMode::Flatten && flattenPick_ &&
           flattenPick_->isChecked() && !flattenCaptured_) {
            const double sampled=base_.height(x,z)-config_.origin_y+
                document_.height_delta(local.x,local.z);
            target_->setValue(sampled);
            flattenCaptured_=true;
        }
        brush.target_height_m=brush.mode==TerrainBrushMode::PaintFlatten?
            layerTarget_->value():target_->value();
        brush.subtract=subtract;
        brush.clay=clay_->isChecked();
        brush.noise_mode=world::TerrainNoiseMode(noiseMode_->currentIndex());
        brush.noise_scale_m=noiseScale_->value();
        brush.erosion_iterations=std::uint32_t(erosionIterations_->value());
        brush.erosion_talus=talus_->value();
        brush.hydraulic_rain_m=rain_->value();
        brush.hydraulic_capacity=sedimentCapacity_->value();
        brush.hydraulic_evaporation=evaporation_->value();
        brush.falloff_fraction=falloffWidth_->value()/100.;
        brush.falloff=world::TerrainBrushFalloff(profile_->currentData().toInt());
        brush.shape=world::TerrainBrushShape(shape_->currentData().toInt());
        brush.pressure=std::clamp(
            brushPressure_->value()*tablet_pressure_,0.,1.);
        brush.clamp_height=clampEnabled_->isChecked();
        brush.min_height_m=brushClampMin_->value();
        brush.max_height_m=brushClampMax_->value();
        brush.smooth_kernel=std::uint32_t(smoothKernel_->value());
        brush.flatten_raise_only=flattenDirection_->currentIndex()==1;
        brush.flatten_lower_only=flattenDirection_->currentIndex()==2;
        brush.alpha_mask=activeAlphaMask_;
        brush.alpha_angle_degrees=alphaAngle_->value();
        if(brush.shape!=world::TerrainBrushShape::Circle && !brush.alpha_mask) {
            setStatus("Load a texture for the Alpha or Pattern brush");
            return;
        }
        if(brush.shape==world::TerrainBrushShape::Alpha && alphaFollow_->isChecked()) {
            if(lastStamp_) {
                const double dx=local.x-lastStamp_->first,dz=local.z-lastStamp_->second;
                if(std::hypot(dx,dz)>.0001)
                    stampAngle_=std::atan2(dz,dx)*(180./3.141592653589793);
            }
            lastStamp_={{local.x,local.z}};
            brush.alpha_angle_degrees+=stampAngle_;
        }
        brush.pattern_tile_m=patternTile_->value();
        brush.layer=std::uint32_t(layer_->currentIndex());
        brush.seed=config_.seed;
        if(brush.mode==TerrainBrushMode::FoliageScatter)
            brush.seed^=std::uint32_t(document_.revision());
        brush.count=std::uint32_t(count_->value());
        const bool standalone=!strokeBefore_;
        if(standalone)beginStroke();
        try {
            const auto revision=document_.revision();
            document_.apply(brush,rawHeightSampler(base_));
            if(document_.revision()!=revision)refresh();
            if(brush.mode==TerrainBrushMode::Ramp) {
                rampAnchor_.reset();
                setStatus("Ramp applied; click the next start point");
            }
        } catch(std::exception const& e){
            setStatus(QString::fromUtf8(e.what()));
        }
        if(standalone)endStroke();
    }
    void refresh() {
        setStatus({});
        if(selectedCell_ && managedCellLabel_)
            managedCellLabel_->setText(QString("Component (%1, %2): %3")
                .arg(selectedCell_->x).arg(selectedCell_->z)
                .arg(document_.component_enabled(*selectedCell_)?"Active":"Deleted"));
        canvas_->update();
        if(viewport_ && hasEditableTarget()) {
            auto material=document_.materials()[0];
            if(material.empty())
                material=configuration_.get<std::string>("material","");
            // Terrain must be visible/editable even before assigning a YMAT.
            // Native renderer uses a neutral untextured fallback in that case.
            viewport_->setTerrainPreview(config_,
                std::make_shared<TerrainEditDocument>(document_),material);
        }
    }
    bool save(bool closeDialog=true) {
        try {
            auto const name=QString::fromStdString(followEntity_).trimmed().toStdString();
            fs::create_directories(asset_path_.parent_path());
            document_.save(asset_path_);
            configuration_.put("seed",config_.seed);
            configuration_.put("chunk_width_m",config_.width_m);
            configuration_.put("render_quads",config_.quads_per_axis);
            configuration_.put("sections_per_axis",config_.sections_per_axis);
            configuration_.put("collision_quads",config_.collision_quads);
            configuration_.put("radius_chunks",config_.radius);
            configuration_.put("max_lod",config_.max_lod);
            configuration_.put("vertical_scale_m",config_.vertical_scale_m);
            configuration_.put("base_height_m",config_.base_height_m);
            configuration_.put("edit_asset",reference_);
            configuration_.put("finite",config_.finite);
            configuration_.put("components_x",config_.components_x);
            configuration_.put("components_z",config_.components_z);
            configuration_.put("origin_x",config_.origin_x);
            configuration_.put("origin_y",config_.origin_y);
            configuration_.put("origin_z",config_.origin_z);
            configuration_.put("yaw_degrees",config_.yaw_degrees);
            if(!document_.materials()[0].empty())
                configuration_.put("material",document_.materials()[0]);
            configuration_.put("follow_entity",name);
            // A missing tracked actor is not a valid runtime bootstrap.
            configuration_.put("enabled",!name.empty());
            pt::write_json(config_path_.string(),configuration_);
            if(closeDialog)accept();
            return true;
        } catch(std::exception const& e) {
            QMessageBox::critical(this,"Terrain save failed",e.what());
            return false;
        }
    }
};
} // namespace
void openTerrainStudio(QWidget* parent,fs::path sceneFile,
                       std::string initialFollowEntity,
                       double focusX,double focusZ,QtEditorViewport* viewport,
                       LandscapeCreateCallback onCreate,
                       std::optional<LandscapeCreateRequest> selectedLandscape) {
    if(sceneFile.empty()){
        QMessageBox::information(parent,"Terrain Studio",
            "Open or save a project scene before creating its terrain.");
        return;
    }
    try {
        if(viewport && qobject_cast<QMainWindow*>(parent)) {
            auto* main=qobject_cast<QMainWindow*>(parent);
            if(auto* old=main->findChild<QDockWidget*>("northstarLandscapeDock",
                                                      Qt::FindDirectChildrenOnly))
                delete old;
            auto pendingDock=std::make_unique<QDockWidget>("Landscape",main);
            auto* dock=pendingDock.get();
            dock->setObjectName("northstarLandscapeDock");
            dock->setAllowedAreas(Qt::LeftDockWidgetArea|Qt::RightDockWidgetArea);
            dock->setFeatures(QDockWidget::DockWidgetClosable|
                              QDockWidget::DockWidgetMovable);
            auto* editor=new TerrainStudioDialog(dock,std::move(sceneFile),
                std::move(initialFollowEntity),focusX,focusZ,viewport,
                std::move(onCreate),std::move(selectedLandscape),true);
            editor->setWindowFlags(Qt::Widget);
            dock->setWidget(editor);
            QObject::connect(editor,&QDialog::finished,dock,[dock]{dock->close();});
            main->addDockWidget(Qt::LeftDockWidgetArea,dock);
            pendingDock.release();
            dock->setMinimumWidth(300);
            dock->show();
            main->resizeDocks({dock},{345},Qt::Horizontal);
            dock->raise();
        } else if(viewport) {
            // Standalone embed hosts without QMainWindow keep the old path.
            auto* dialog=new TerrainStudioDialog(parent,std::move(sceneFile),
                            std::move(initialFollowEntity),focusX,focusZ,viewport,
                            std::move(onCreate),std::move(selectedLandscape));
            dialog->setAttribute(Qt::WA_DeleteOnClose,true);
            dialog->setWindowModality(Qt::NonModal);
            dialog->show();
            dialog->raise();
        } else {
            TerrainStudioDialog dialog(parent,std::move(sceneFile),
                                       std::move(initialFollowEntity),focusX,focusZ,nullptr,
                                       std::move(onCreate),std::move(selectedLandscape));
            dialog.exec();
        }
    } catch(std::exception const& e) {
        QMessageBox::critical(parent,"Terrain Studio",e.what());
    }
}
} // namespace northstarcpp::editor
