#include "qt_material_gpu_preview.hpp"
#include "qt_editor_viewport.hpp"
#include "qt_material_authoring.hpp"
#include "../render/shared/materials/material_variants.hpp"
#include <northstarcpp/material.hpp>
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonArray>
#include "editor_tools.hpp"
#include <northstarcpp/geometry_scene.hpp>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSlider>
#include <cmath>
#include <sstream>
#include <locale>
#include <fstream>
#include <iterator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QElapsedTimer>
#include <QSet>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QSaveFile>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace northstarcpp::editor {
namespace {
constexpr auto previewReference="Materials/Preview.ymat";
std::filesystem::path diskPath(QString const& path) {
    return std::filesystem::u8path(path.toUtf8().toStdString());
}
QString qpath(std::filesystem::path const& path) {
    auto s=path.generic_u8string();
    return QString::fromUtf8(s.data(),int(s.size()));
}
northstarcpp::MaterialFunctionResolver functionResolver(
    std::filesystem::path const& root) {
    return [root](std::string const& reference) {
        return material_authoring::material_function_source(root,reference);
    };
}
} // namespace

MaterialGpuPreview::MaterialGpuPreview(
    std::filesystem::path contentRoot,QWidget* parent)
    :QWidget(parent),contentRoot_(std::move(contentRoot)),
     scratch_(QStringLiteral("northstar-material-preview-XXXXXX")) {
    setObjectName("northstarMaterialGpuPreview");
    setMinimumWidth(330);
    auto* layout=new QVBoxLayout(this);
    auto* title=new QLabel("PREVIEW  /  LIT PBR",this);
    title->setObjectName("materialPreviewHeader");
    title->setStyleSheet(
        "font-weight:700;color:#d7e0e8;font-size:12px;"
        "letter-spacing:1px;padding:3px 0");
    layout->addWidget(title);
    auto* control=new QHBoxLayout;
    mesh_=new QComboBox(this);
    mesh_->setObjectName("materialPreviewMesh");
    // UE default mesh set plus NorthStar's additional torus fixture.
    // Append new shapes so older saved indices remain stable.
    mesh_->addItems({"Sphere","Cube","Torus","Plane","Cylinder"});
    mesh_->setToolTip("Preview geometry; changes only the isolated preview scene.");
    auto* focus=new QPushButton("Focus",this);
    focus->setObjectName("materialPreviewFocusCamera");
    focus->setToolTip("Frame the preview asset with the editor orbit camera.");
    focus->setMaximumWidth(65);
    grid_=new QCheckBox("GPU Grid",this);
    grid_->setChecked(false);
    grid_->setObjectName("materialPreviewGrid");
    grid_->setToolTip("Display a non-colliding 3D reference grid in the GPU scene.");
    control->addWidget(new QLabel("Mesh",this));
    control->addWidget(mesh_,1);
    control->addWidget(focus);
    control->addWidget(grid_);
    layout->addLayout(control);
    // The existing engine.render.light Scene V3 bridge supplies this key light
    // to providers which support deferred dynamic lighting (no ABI change).
    auto* lighting=new QHBoxLayout;
    auto* power=new QDoubleSpinBox(this);
    power->setObjectName("materialPreviewLightIntensity");
    power->setRange(0.,20.);
    power->setSingleStep(.25);
    power->setValue(3.);
    power->setToolTip("Key light intensity; rendered via engine.render.light");
    auto* azimuth=new QSlider(Qt::Horizontal,this);
    azimuth->setObjectName("materialPreviewLightAzimuth");
    azimuth->setRange(-180,180);
    azimuth->setValue(30);
    lighting->addWidget(new QLabel("Key Light",this));
    lighting->addWidget(power);
    lighting->addWidget(new QLabel("Angle",this));
    lighting->addWidget(azimuth,1);
    layout->addLayout(lighting);
    auto updateKeyLight=[this,power,azimuth] {
        scene_.components.erase(
            std::remove_if(scene_.components.begin(),scene_.components.end(),
                [](auto const& c){return c.type=="engine.render.light";}),
            scene_.components.end());
        auto const angle=double(azimuth->value())*3.141592653589793/180.;
        northstarcpp::SceneComponentBlob light{};
        light.type="engine.render.light";
        light.version=1;
        light.entity_id=0; // absolute world-space studio fixture
        std::ostringstream value;
        value.imbue(std::locale::classic());
        value.precision(8);
        value<<(3.*std::sin(angle))<<" 3 "<<(3.*std::cos(angle))
             <<" 9 1 0.95 0.86 "<<power->value()
             <<" 0 -1 0 -1";
        light.payload=value.str();
        scene_.components.push_back(std::move(light));
        if(viewport_) {
            viewport_->setScene(&scene_);
            if(started_&&viewport_->gpuActive())viewport_->renderGpuNow();
        }
    };
    connect(power,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this,[updateKeyLight](double){updateKeyLight();});
    connect(azimuth,&QSlider::valueChanged,this,
            [updateKeyLight](int){updateKeyLight();});
    updateKeyLight();
    viewport_=new QtEditorViewport(this);
    viewport_->setObjectName("materialGpuPreviewViewport");
    viewport_->setMinimumHeight(300);
    layout->addWidget(viewport_,1);
    status_=new QLabel("Preparing native GPU surface...",this);
    status_->setObjectName("materialGpuPreviewStatus");
    status_->setWordWrap(true);
    status_->setStyleSheet("color:#a6bbca;");
    layout->addWidget(status_);
    // Keep the 3D viewport dominant, as in UE's preview/details layout.
    // GPU diagnostics remain available without consuming preview height.
    auto* advancedToggle=new QToolButton(this);
    advancedToggle->setObjectName("materialPreviewAdvancedToggle");
    advancedToggle->setText("Shader & GPU Statistics");
    advancedToggle->setArrowType(Qt::RightArrow);
    advancedToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    advancedToggle->setCheckable(true);
    advancedToggle->setChecked(false);
    auto* advancedPanel=new QWidget(this);
    advancedPanel->setObjectName("materialPreviewAdvancedStats");
    auto* advancedLayout=new QVBoxLayout(advancedPanel);
    advancedLayout->setContentsMargins(3,3,3,2);
    advancedLayout->setSpacing(4);
    advancedPanel->setVisible(false);
    layout->addWidget(advancedToggle);
    layout->addWidget(advancedPanel);
    connect(advancedToggle,&QToolButton::toggled,this,
        [advancedToggle,advancedPanel](bool enabled) {
            advancedToggle->setArrowType(
                enabled?Qt::DownArrow:Qt::RightArrow);
            advancedPanel->setVisible(enabled);
        });
    preflightStats_=new QLabel(
        "CPU graph validation: idle | Compiler jobs: 0 | Cache hits: 0",this);
    preflightStats_->setObjectName("materialPreviewCompileStats");
    preflightStats_->setStyleSheet("color:#86adc5;font-size:11px");
    advancedLayout->addWidget(preflightStats_);
    auto* timingRow=new QHBoxLayout;
    auto* timingButton=new QPushButton("Sample GPU Timestamps",this);
    timingButton->setObjectName("materialPreviewSampleGpuTiming");
    timingButton->setToolTip(
        "One-shot hardware timestamp readback of the latest GPU frame. "
        "Readback can stall the GPU; these values are not CPU wall-time.");
    gpuHardwareStats_=new QLabel(
        "GPU timing: not sampled (hardware readback is manual)",this);
    gpuHardwareStats_->setObjectName("materialPreviewGpuTimingStats");
    gpuHardwareStats_->setWordWrap(true);
    gpuHardwareStats_->setStyleSheet("color:#86adc5;font-size:11px");
    timingRow->addWidget(timingButton);
    timingRow->addWidget(gpuHardwareStats_,1);
    advancedLayout->addLayout(timingRow);
    connect(timingButton,&QPushButton::clicked,this,[this] {
        auto const stats=viewport_?viewport_->gpuFrameTiming():
            std::optional<NorthStarRenderTimingStats>{};
        if(!stats || !stats->valid) {
            gpuHardwareStats_->setText(
                "GPU timestamps unavailable: the active renderer did not "
                "return a valid completed hardware sample.");
            return;
        }
        gpuHardwareStats_->setText(QString(
            "GPU frame: %1 ms | Opaque: %2 | Deferred: %3 | "
            "PostFX: %4 | HUD: %5 (timestamp frequency %6 Hz)")
            .arg(stats->total_gpu_ms,0,'f',3)
            .arg(stats->opaque_gpu_ms,0,'f',3)
            .arg(stats->deferred_gpu_ms,0,'f',3)
            .arg(stats->postfx_gpu_ms,0,'f',3)
            .arg(stats->hud_gpu_ms,0,'f',3)
            .arg(qulonglong(stats->gpu_timestamp_frequency_hz)));
    });
    // Explicit multi-frame device timestamps for the isolated preview scene.
    // This does not report a draw-call-specific material shader cost.
    // Read actual timestamp scopes around opaque authored GBuffer batches.
    auto* drawButton=new QPushButton("Sample Material Draw GPU",this);
    drawButton->setObjectName("materialPreviewSampleDrawGpu");
    drawButton->setToolTip(
        "Start Editor with NORTHSTARCPP_MATERIAL_TIMING=1. Actual GPU "
        "draw-batch timestamps, not total-frame time.");
    auto* drawStats=new QLabel("Material draw timing not sampled",this);
    drawStats->setObjectName("materialPreviewDrawGpuStats");
    drawStats->setWordWrap(true);
    drawStats->setStyleSheet("color:#86adc5;font-size:11px");
    advancedLayout->addWidget(drawButton);
    advancedLayout->addWidget(drawStats);
    connect(drawButton,&QPushButton::clicked,this,[this,drawStats] {
        auto const report=viewport_?viewport_->gpuMaterialTiming():
            std::optional<NorthStarMaterialTimingReport>{};
        if(!report) {
            drawStats->setText(
                "Material GPU timestamps unavailable; set "
                "NORTHSTARCPP_MATERIAL_TIMING=1 before launching.");
            return;
        }
        QStringList lines;
        lines.append(QString("%1 measured batches, %2 skipped")
                         .arg(report->scope_count).arg(report->truncated));
        for(unsigned i=0;i<report->scope_count&&i<6;++i) {
            auto const& row=report->scopes[i];
            lines.append(QString(
                "Batch %1 | Material %2 | PSO variant %3 | %4 vertices | %5 ms")
                .arg(row.batch_index)
                .arg(QString::number(row.material_id_hash,16))
                .arg(QString::number(row.pso_variant_hash,16))
                .arg(row.vertex_count)
                .arg(row.valid?QString::number(row.gpu_ms,'f',4):
                              QStringLiteral("invalid")));
        }
        drawStats->setText(lines.join(" | "));
    });
    gpuBenchmarkButton_=new QPushButton("Benchmark GPU (64 frames)",this);
    gpuBenchmarkButton_->setObjectName("materialPreviewBenchmarkGpu");
    gpuBenchmarkButton_->setToolTip(
        "64 device-timestamp samples after 8 warm-up frames; includes "
        "lighting, sky and post-processing. Readback may stall the GPU.");
    advancedLayout->addWidget(gpuBenchmarkButton_);
    gpuBenchmarkStats_=new QLabel(
        "Preview GPU benchmark: not sampled (scene, not individual draw)",this);
    gpuBenchmarkStats_->setWordWrap(true);
    gpuBenchmarkStats_->setObjectName("materialPreviewGpuBenchmarkStats");
    gpuBenchmarkStats_->setStyleSheet("color:#86adc5;font-size:11px");
    advancedLayout->addWidget(gpuBenchmarkStats_);
    gpuBenchmarkTimer_=new QTimer(this);
    gpuBenchmarkTimer_->setInterval(16);
    connect(gpuBenchmarkButton_,&QPushButton::clicked,this,[this] {
        if(!viewport_||!viewport_->gpuActive()||preflightInFlight_) {
            gpuBenchmarkStats_->setText("GPU benchmark unavailable: renderer "
                                        "or material compile not ready.");
            return;
        }
        benchmarkFrameMs_.clear();
        benchmarkOpaqueMs_.clear();
        benchmarkDeferredMs_.clear();
        gpuBenchmarkFrames_=0;
        gpuBenchmarkRevision_=revision_;
        gpuBenchmarkButton_->setEnabled(false);
        gpuBenchmarkStats_->setText("Sampling device GPU timestamps...");
        setProperty("materialGpuBenchmarkSamples",0);
        gpuBenchmarkTimer_->start();
    });
    connect(gpuBenchmarkTimer_,&QTimer::timeout,this,[this] {
        auto stop=[this](QString const& message) {
            gpuBenchmarkTimer_->stop();
            gpuBenchmarkButton_->setEnabled(true);
            gpuBenchmarkStats_->setText(message);
        };
        if(!viewport_||!viewport_->gpuActive()||
           gpuBenchmarkRevision_!=revision_) {
            stop("GPU benchmark cancelled: material changed or GPU unavailable.");
            return;
        }
        if(!viewport_->renderGpuNow()) {
            stop("GPU benchmark failed: preview frame not rendered.");
            return;
        }
        auto const sample=viewport_->gpuFrameTiming();
        if(gpuBenchmarkFrames_>=8&&sample&&sample->valid&&
           sample->gpu_timestamp_frequency_hz&&
           std::isfinite(sample->total_gpu_ms)&&
           std::isfinite(sample->opaque_gpu_ms)&&
           std::isfinite(sample->deferred_gpu_ms)&&
           sample->total_gpu_ms>0) {
            benchmarkFrameMs_.push_back(sample->total_gpu_ms);
            benchmarkOpaqueMs_.push_back(sample->opaque_gpu_ms);
            benchmarkDeferredMs_.push_back(sample->deferred_gpu_ms);
            setProperty("materialGpuBenchmarkSamples",
                        int(benchmarkFrameMs_.size()));
        }
        ++gpuBenchmarkFrames_;
        if(gpuBenchmarkFrames_<72) {
            if(gpuBenchmarkFrames_%8==0)
                gpuBenchmarkStats_->setText(QString(
                    "Sampling GPU (%1/64)...")
                    .arg(benchmarkFrameMs_.size()));
            return;
        }
        gpuBenchmarkTimer_->stop();
        gpuBenchmarkButton_->setEnabled(true);
        if(benchmarkFrameMs_.size()<48) {
            gpuBenchmarkStats_->setText(QString(
                "Insufficient valid hardware GPU samples: %1/64")
                .arg(benchmarkFrameMs_.size()));
            return;
        }
        auto percentile=[](std::vector<double> values,double f) {
            std::sort(values.begin(),values.end());
            double const index=f*double(values.size()-1);
            auto const lower=std::size_t(index);
            auto const upper=std::min(lower+1,values.size()-1);
            return values[lower]+(values[upper]-values[lower])*(index-lower);
        };
        gpuBenchmarkStats_->setText(QString(
            "Preview GPU (n=%1): frame p50/p95/p99 %2 / %3 / %4 ms; "
            "opaque p50 %5 ms; deferred p50 %6 ms. "
            "Scene-level, not material draw-call cost.")
            .arg(benchmarkFrameMs_.size())
            .arg(percentile(benchmarkFrameMs_,.50),0,'f',3)
            .arg(percentile(benchmarkFrameMs_,.95),0,'f',3)
            .arg(percentile(benchmarkFrameMs_,.99),0,'f',3)
            .arg(percentile(benchmarkOpaqueMs_,.50),0,'f',3)
            .arg(percentile(benchmarkDeferredMs_,.50),0,'f',3));
    });
    throttle_=new QTimer(this);
    throttle_->setSingleShot(true);
    throttle_->setInterval(250);
    connect(throttle_,&QTimer::timeout,this,[this]{updatePreview();});
    functionWatcher_=new QFileSystemWatcher(this);
    connect(functionWatcher_,&QFileSystemWatcher::fileChanged,this,
            [this](QString const&) {
        ++revision_;
        refreshFunctionWatchers(); // QSaveFile can replace the watched inode.
        throttle_->start();        // Function edits must invalidate GPU preview.
    });
    connect(mesh_,QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,[this](int index){setMesh(index);});
    connect(focus,&QPushButton::clicked,this,[this] {
        if(!viewport_)return;
        viewport_->frameAll();
        if(started_&&viewport_->gpuActive())viewport_->renderGpuNow();
    });
    connect(grid_,&QCheckBox::toggled,this,[this](bool enabled){setGrid(enabled);});
    connect(viewport_,&QtEditorViewport::gpuUnavailable,this,
            [this](QString const& error){
                status_->setText("GPU preview unavailable: "+error+
                    ". Scene uses the safe Qt proxy; no material was saved.");
                status_->setStyleSheet("color:#e8a1a1;");
            });
    scene_.version=3;
    scene_.name="Material Preview";
    scene_.layers.push_back({"Default",true});
    auto actor=northstarcpp::SceneObject{};
    actor.name="Preview Object";
    actor.node.id=1;
    actor.node.layer="Default";
    actor.node.collision=false;
    actor.size=2.0f;
    scene_.objects.push_back(std::move(actor));
    northstarcpp::register_geometry_primitive_component();
    northstarcpp::editor_tools::assign_actor_material(
        scene_,0,previewReference);
    setMesh(0);
    viewport_->setScene(&scene_);
    viewport_->setSelected(-1);
    viewport_->setShowGrid(false);
    northstarcpp::CameraPose camera=viewport_->camera().pose;
    camera.position={2.5f,1.7f,-3.6f};
    camera.yaw=-0.61f;camera.pitch=-0.3f;
    viewport_->setCameraPose(camera);
    viewport_->setOrbitMode(true,{0.f,1.f,0.f},4.5f);
    if(scratch_.isValid())
        viewport_->setAssetSources(diskPath(scratch_.path()));
}
void MaterialGpuPreview::setMesh(int index) {
    if(scene_.objects.empty())return;
    scene_.components.erase(
        std::remove_if(scene_.components.begin(),scene_.components.end(),
                       [](auto const& component){
            return component.type==northstarcpp::geometry_primitive_component;
        }),scene_.components.end());
    NorthStarGeometryRequest request{};
    request.size=sizeof(request);
    if(index==2) {
        request.kind=NORTHSTAR_GEOMETRY_TORUS;
        request.a=.78f;
        request.b=.29f;
        request.u=40;
        request.v=20;
    }else {
        request.kind=NORTHSTAR_GEOMETRY_SOLID;
        request.shape=index==1?0u:
                      index==3?1u:
                      index==4?3u:4u;
        request.a=1.f;request.b=1.f;
        // SOLID shapes use fixed provider tessellation: u/v must be zero.
        request.u=0;request.v=0;
    }
    scene_.components.push_back(
        northstarcpp::make_geometry_primitive_component(1,request));
    if(viewport_) {
        viewport_->setScene(&scene_);
        if(started_ && viewport_->gpuActive())viewport_->renderGpuNow();
    }
}
void MaterialGpuPreview::setGrid(bool enabled) {
    if(scene_.objects.empty())return;
    scene_.objects.resize(1);
    if(enabled) {
        constexpr float extent=4.f;
        for(int i=-4;i<=4;++i) {
            auto addLine=[&](bool alongX) {
                northstarcpp::SceneObject line{};
                line.name="Preview Grid";
                line.node.id=std::uint64_t(100+scene_.objects.size());
                line.node.layer="Default";
                line.node.collision=false;
                line.position={alongX?0.f:float(i),-.06f,
                               alongX?float(i):0.f};
                line.size=1.f;
                line.node.scale=alongX?
                    northstarcpp::Vector3{extent*2.f,.015f,.015f}:
                    northstarcpp::Vector3{.015f,.015f,extent*2.f};
                line.color=i==0?0x618ca4u:0x344b5fu;
                scene_.objects.push_back(std::move(line));
            };
            addLine(true);
            addLine(false);
        }
    }
    viewport_->setScene(&scene_);
    if(started_ && viewport_->gpuActive())viewport_->renderGpuNow();
}
bool MaterialGpuPreview::beginGpuNodeReadback() {
    return viewport_ && viewport_->beginRenderedFrameCapture();
}
QImage MaterialGpuPreview::pollGpuNodeReadback() {
    return viewport_ ? viewport_->pollRenderedFrameCapture() : QImage{};
}
QImage MaterialGpuPreview::captureGpuNodePreview() {
    if(!viewport_ || !viewport_->gpuActive())return {};
    // True device readback through the same graphics provider as Player.
    // Call only after gpuLastDrawnRevision reaches gpuRequestedRevision.
    return viewport_->captureRenderedFrame().toImage();
}
bool MaterialGpuPreview::gpuActive() const {
    return viewport_ && viewport_->gpuActive();
}
QString MaterialGpuPreview::diagnostic() const {
    return status_?status_->text():QString{};
}
void MaterialGpuPreview::start() {
    if(started_)return;
    if(!scratch_.isValid()) {
        status_->setText("Cannot create isolated preview assets directory.");
        return;
    }
    // The very first GPU frame must never resolve a missing preview material.
    // Validate/stage before creating the engine.render swapchain.
    QString diagnostic;
    if(pending_.isEmpty() || !stage(pending_,&diagnostic)) {
        status_->setText("Preview material not ready: "+diagnostic);
        return;
    }
    started_=true;
    viewport_->setDrawMode(QtEditorViewport::DrawMode::EngineGpu);
    if(!viewport_->gpuActive()) {
        status_->setText("GPU preview unavailable; renderer or graphics driver not ready.");
        return;
    }
    if(viewport_->renderGpuNow()) {
        status_->setText(diagnostic);
        status_->setStyleSheet("color:#a6d3bc;");
        setProperty("gpuLastDrawnRevision",qulonglong(revision_));
        emit gpuFrameRendered();
    }
}
void MaterialGpuPreview::setNodePreviewWorkerMode(bool enabled) {
    if(throttle_)throttle_->setInterval(enabled?0:250);
}
void MaterialGpuPreview::setMaterial(QJsonObject descriptor) {
    // Identical snapshots must not invalidate an already staged/queued GPU
    // preview; function-file edits are separately tracked by the watcher.
    if(descriptor==pending_)return;
    pending_=std::move(descriptor);
    ++revision_; // In-flight compile results from older edits are discarded.
    setProperty("gpuRequestedRevision",qulonglong(revision_));
    refreshFunctionWatchers();
    throttle_->start();
}
void MaterialGpuPreview::refreshFunctionWatchers() {
    if(!functionWatcher_)return;
    auto previous=functionWatcher_->files();
    if(!previous.isEmpty())functionWatcher_->removePaths(previous);
    QSet<QString> visited;
    std::function<void(QJsonObject const&,unsigned)> traverse;
    traverse=[&](QJsonObject const& graph,unsigned depth) {
        if(depth>4||visited.size()>16)return;
        for(auto const& raw:graph.value("nodes").toArray()) {
            auto node=raw.toObject();
            if(node.value("op").toString()!="function")continue;
            auto ref=node.value("path").toString();
            if(visited.contains(ref)||ref.isEmpty())continue;
            visited.insert(ref);
            try {
                auto path=material_authoring::resolve_existing(contentRoot_,ref);
                auto full=qpath(path);
                functionWatcher_->addPath(full);
                auto source=QByteArray::fromStdString(
                    material_authoring::material_function_source(
                        contentRoot_,ref.toUtf8().toStdString()));
                auto descriptor=QJsonDocument::fromJson(source);
                if(descriptor.isObject())traverse(descriptor.object(),depth+1);
            }catch(std::exception const&) {
                // The async graph compiler provides the actual error.
            }
        }
    };
    traverse(pending_.value("graph").toObject(),0);
}
bool MaterialGpuPreview::stage(QJsonObject const& descriptor,QString* reason) {
    if(!scratch_.isValid()) {
        if(reason)*reason="Isolated preview directory is not available.";
        return false;
    }
    namespace ma=material_authoring;
    try {
        QJsonObject staged=descriptor;
        // Temporary assets never touch or overwrite the edited project file.
        // Only validated, bounded existing project textures may be mirrored.
        constexpr std::uintmax_t maxTextureBytes=64ull*1024*1024;
        QStringList absent;
        auto assets=diskPath(scratch_.path())/"assets";
        std::error_code ec;
        std::filesystem::create_directories(assets/"Materials",ec);
        if(ec)throw std::runtime_error("Cannot create preview material assets");
        for(auto const* key:{"base_color_texture","normal_texture",
                             "roughness_texture","metallic_texture",
                             "emissive_texture"}) {
            QString ref=staged.value(key).toString();
            if(ref.isEmpty())continue;
            try {
                auto file=ma::resolve_existing(contentRoot_,ref);
                if(!ma::is_texture(ref))
                    throw std::invalid_argument("Unsupported preview texture");
                auto const size=std::filesystem::file_size(file);
                if(size>maxTextureBytes)
                    throw std::invalid_argument("Texture exceeds preview budget");
                auto target=assets/diskPath(ref);
                std::filesystem::create_directories(target.parent_path(),ec);
                if(ec)throw std::runtime_error("Cannot stage preview texture");
                if(!QFile::exists(qpath(target)) ||
                   QFileInfo(qpath(target)).size()!=qint64(size)) {
                    QFile::remove(qpath(target));
                    if(!QFile::copy(qpath(file),qpath(target)))
                        throw std::runtime_error("Cannot mirror preview texture");
                }
            }catch(std::exception const&) {
                // Missing sources are signaled; they do not crash authoring.
                absent.append(QString::fromLatin1(key)+": "+ref);
                staged.insert(key,"");
            }
        }
        // Expand Material Functions from the project VFS before staging the
        // isolated GPU file: the scratch root has no access to authoring files.
        if(staged.value("graph").isObject()) {
            auto const input=QJsonDocument(staged.value("graph").toObject())
                .toJson(QJsonDocument::Compact);
            auto lowered=northstarcpp::expand_material_graph_functions(
                input.toStdString(),functionResolver(contentRoot_));
            auto document=QJsonDocument::fromJson(
                QByteArray::fromStdString(lowered));
            if(!document.isObject())
                throw std::runtime_error("Invalid expanded material function graph");
            staged["graph"]=document.object();
        }
        ma::save_descriptor(assets,previewReference,staged);
        if(reason) {
            *reason=absent.isEmpty()?
                "Live GPU PBR preview (engine.render). Drag: orbit; wheel: zoom.":
                "Preview missing "+QString::number(absent.size())+
                " texture(s): "+absent.join("; ");
        }
        return true;
    }catch(std::exception const& e) {
        if(reason)*reason=QString::fromUtf8(e.what());
        return false;
    }
}
bool MaterialGpuPreview::stageForTest(QJsonObject descriptor,QString* reason) {
    return stage(descriptor,reason);
}
void MaterialGpuPreview::updatePreview() {
    if(pending_.isEmpty() || preflightInFlight_)return;
    auto descriptor=pending_;
    if(!descriptor.contains("graph")) {
        applyPreflight(descriptor,{});
        return;
    }
    QByteArray const graph=QJsonDocument(descriptor.value("graph").toObject())
        .toJson(QJsonDocument::Compact);
    auto const graphNodes=descriptor.value("graph").toObject()
        .value("nodes").toArray();
    bool const hasFunctions=std::any_of(
        graphNodes.begin(),graphNodes.end(),
        [](QJsonValue const& node) {
            return node.toObject().value("op").toString()=="function";
        });
    // An unchanged function graph may resolve different VFS source after
    // a material-function save; do not cache by graph JSON alone.
    if(!hasFunctions && preflightCache_.contains(graph)) {
        ++preflightCacheHits_;
        setProperty("preflightCacheHits",qulonglong(preflightCacheHits_));
        preflightStats_->setText(QString(
            "CPU graph preflight: cache hit | Jobs: %1 | Cached: %2")
                .arg(preflightBuilds_).arg(preflightCacheHits_));
        applyPreflight(descriptor,preflightCache_.value(graph));
        return;
    }
    quint64 const revision=revision_;
    preflightInFlight_=true;
    setProperty("preflightInFlight",true);
    ++preflightBuilds_;
    setProperty("preflightBuilds",qulonglong(preflightBuilds_));
    preflightStats_->setText(QString(
        "CPU graph preflight: compiling | Jobs: %1 | Cached: %2")
            .arg(preflightBuilds_).arg(preflightCacheHits_));
    auto* watcher=new QFutureWatcher<PreflightOutcome>(this);
    connect(watcher,&QFutureWatcher<PreflightOutcome>::finished,this,
            [this,watcher,descriptor,graph,revision,hasFunctions] {
        auto const result=watcher->result();
        watcher->deleteLater();
        preflightInFlight_=false;
        setProperty("preflightInFlight",false);
        // Never stage old GPU assets or errors after the user has edited the
        // graph again. Schedule only the latest revision: one CPU job at a time.
        if(revision!=revision_) {
            throttle_->start(0);
            return;
        }
        if(!hasFunctions) {
            if(preflightCache_.size()>=64)preflightCache_.clear();
            preflightCache_.insert(graph,result.diagnostic);
        }
        preflightStats_->setText(QString(
            "CPU graph preflight: %1 ms | Jobs: %2 | Cached: %3")
                .arg(double(result.compileNanoseconds)/1000000.,0,'f',2)
                .arg(preflightBuilds_).arg(preflightCacheHits_));
        applyPreflight(descriptor,result.diagnostic);
    });
    auto const root=contentRoot_;
    watcher->setFuture(QtConcurrent::run([graph,root]() -> PreflightOutcome {
        QElapsedTimer timer;
        timer.start();
        PreflightOutcome result;
        try {
            std::string hlsl=northstarcpp::compile_material_graph_with_functions(
                graph.toStdString(),functionResolver(root));
            (void)northstarcpp::shaders::material_shader_prefix(
                hlsl.data(),static_cast<unsigned>(hlsl.size()),0,0.5f);
        }catch(std::exception const& error) {
            result.diagnostic=QString::fromUtf8(error.what());
        }
        result.compileNanoseconds=timer.nsecsElapsed();
        return result;
    }));
}
void MaterialGpuPreview::applyPreflight(
    QJsonObject const& descriptor,QString const& error) {
    if(!error.isEmpty()) {
        status_->setText("Graph compiler rejected: "+error);
        status_->setStyleSheet("color:#e8a1a1;");
        emit shaderDiagnostic(error);
        return;
    }
    QString diagnostic;
    if(!stage(descriptor,&diagnostic)) {
        status_->setText("Material compilation rejected: "+diagnostic);
        emit shaderDiagnostic(diagnostic);
        status_->setStyleSheet("color:#e8a1a1;");
        return;
    }
    if(!started_) {
        start(); // A formerly invalid graph may become valid after editing.
        return;
    }
    if(!viewport_->gpuActive())return;
    // Re-mount asset sources to invalidate the current renderer's material
    // cache. This is the SAME engine.render path as Player, not QPainter.
    viewport_->setAssetSources(diskPath(scratch_.path()));
    bool const drawn=viewport_->renderGpuNow();
    if(drawn) {
        setProperty("gpuLastDrawnRevision",qulonglong(revision_));
        emit gpuFrameRendered();
    }
    status_->setText(drawn?diagnostic:
        "Material staged, but native GPU draw failed. Check renderer diagnostics.");
    status_->setStyleSheet(drawn?"color:#a6d3bc;":"color:#e8a1a1;");
}
} // namespace northstarcpp::editor
