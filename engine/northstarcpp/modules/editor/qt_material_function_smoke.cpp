// Qt + GPU Material Function end-to-end regression. Creates an isolated
// function source, validates visual pins and stages the expanded GPU material.
#include "qt_material_graph_editor.hpp"
#include "qt_material_gpu_preview.hpp"
#include "qt_material_node_preview_baker.hpp"
#include "qt_material_node_preview_scheduler.hpp"
#include "qt_material_node_visual.hpp"
#include "qt_material_authoring.hpp"
#include "qt_editor_viewport.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/material.hpp>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QGraphicsView>
#include <QJsonObject>
#include <QFileInfo>
#include <QLabel>
#include <QSet>
#include <QPushButton>
#include <QToolButton>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdint>
#include <iostream>
#include <stdexcept>

int run_material_function_smoke() {
    namespace ma=northstarcpp::editor::material_authoring;
    try {
        QTemporaryDir dir("northstar-material-function-XXXXXX");
        if(!dir.isValid())throw std::runtime_error("Cannot create project root");
        auto const root=std::filesystem::u8path(
            dir.path().toUtf8().toStdString());
        QDir().mkpath(dir.path()+"/MaterialFunctions");
        QJsonObject definition{
            {"schema","northstar.material-function.v1"},
            {"name","Multiply For GPU"},
            {"inputs",QJsonArray{
                QJsonObject{{"name","color"},{"type","vector4"}},
                QJsonObject{{"name","tint"},{"type","vector4"}}
            }},
            {"outputs",QJsonArray{
                QJsonObject{{"name","result"},{"type","vector4"},{"node","mul"}}
            }},
            {"nodes",QJsonArray{
                QJsonObject{{"id","in_color"},{"op","function_input"},{"name","color"}},
                QJsonObject{{"id","in_tint"},{"op","function_input"},{"name","tint"}},
                QJsonObject{{"id","mul"},{"op","multiply"},{"a","in_color"},{"b","in_tint"}}
            }}
        };
        QFile function(dir.path()+"/MaterialFunctions/Multiply.material-function.json");
        if(!function.open(QIODevice::WriteOnly|QIODevice::Truncate))
            throw std::runtime_error("Cannot save function fixture");
        auto bytes=QJsonDocument(definition).toJson(QJsonDocument::Compact);
        if(function.write(bytes)!=bytes.size())
            throw std::runtime_error("Cannot write function fixture");
        function.close();
        if(!ma::list_material_functions(root).contains(
            "MaterialFunctions/Multiply.material-function.json"))
            throw std::runtime_error("Function not enumerated in authoring palette");

        QJsonObject graph{
            {"nodes",QJsonArray{
                QJsonObject{{"id","color"},{"op","parameter"},{"parameter","base_color"},
                            {"x",-350},{"y",40}},
                QJsonObject{{"id","tint"},{"op","color"},
                            {"value",QJsonArray{0.8,0.7,0.6,1.0}},{"x",-350},{"y",200}},
                QJsonObject{{"id","call"},{"op","function"},
                            {"path","MaterialFunctions/Multiply.material-function.json"},
                            {"output","result"},
                            {"inputs",QJsonObject{{"color","color"},{"tint","tint"}}},
                            {"x",50},{"y",60}}
            }},
            {"outputs",QJsonObject{{"base_color","call"}}}
        };
        northstarcpp::editor::MaterialGraphEditor editor(graph,nullptr,root);
        QString reason;
        if(!editor.validate(&reason))
            throw std::runtime_error("GUI graph rejected function: "+reason.toStdString());
        auto* canvas=editor.findChild<QGraphicsView*>("materialGraphCanvas");
        if(!canvas)
            throw std::runtime_error("Material Function visual graph missing");
        if(!editor.graph().value("nodes").toArray().size())
            throw std::runtime_error("Material Function node not serializable");
        QJsonObject material{{"schema",1},{"name","FunctionGpuAcceptance"},
             {"shader","standard_lit"},{"base_color","#c0aabb"},
             {"metallic",0.2},{"roughness",0.5},{"graph",graph}};
        ma::save_descriptor(root,"Materials/FunctionGpu.ymat",material);
        auto decoded=ma::load_descriptor(root,"Materials/FunctionGpu.ymat");
        if(!decoded.value("graph").isObject())
            throw std::runtime_error("Saved function call lost");
        northstarcpp::AssetStore assets;
        assets.mount_directory("",root);
        auto loaded=northstarcpp::load_material_definition(
            assets,"Materials/FunctionGpu.ymat");
        if(loaded.graph_shader_defines.find("NS_GRAPH_BASE")==std::string::npos)
            throw std::runtime_error("Runtime VFS did not link Material Function");

        northstarcpp::editor::MaterialGpuPreview preview(root);
        preview.resize(640,600);
        preview.show();
        if(!preview.stageForTest(material,&reason))
            throw std::runtime_error("GPU function staging rejected: "+reason.toStdString());
        preview.setMaterial(material);
        QCoreApplication::processEvents();
        preview.start();
        QCoreApplication::processEvents();
        if(!preview.gpuActive())
            throw std::runtime_error("GPU material function surface unavailable");
        auto* focus=preview.findChild<QPushButton*>(
            "materialPreviewFocusCamera");
        auto* advancedToggle=preview.findChild<QToolButton*>(
            "materialPreviewAdvancedToggle");
        auto* advancedPanel=preview.findChild<QWidget*>(
            "materialPreviewAdvancedStats");
        if(!focus || !advancedToggle || !advancedPanel || advancedPanel->isVisible())
            throw std::runtime_error(
                "Material Preview camera toolbar or collapsible stats missing");
        // Do not move the deterministic capture camera in this test.
        // The Focus action is exercised separately during interactive QA.
        advancedToggle->click();
        QCoreApplication::processEvents();
        if(!advancedPanel->isVisible())
            throw std::runtime_error("Preview stats disclosure did not open");
        advancedToggle->click();
        QCoreApplication::processEvents();
        if(advancedPanel->isVisible())
            throw std::runtime_error("Preview stats disclosure did not close");
        auto* gpu=preview.findChild<northstarcpp::editor::QtEditorViewport*>(
            "materialGpuPreviewViewport");
        if(!gpu||!gpu->renderGpuNow())
            throw std::runtime_error("Native GPU draw of function material failed");
        auto* mesh=preview.findChild<QComboBox*>("materialPreviewMesh");
        if(!mesh||mesh->count()!=5)
            throw std::runtime_error("Material Preview primitive choices incomplete");
        // Cover sphere/cube/torus/plane/cylinder on the real GPU provider;
        // then restore identical camera, geometry and PBR for capture/bench.
        for(int index=0;index<mesh->count();++index) {
            mesh->setCurrentIndex(index);
            QCoreApplication::processEvents();
            if(!gpu->renderGpuNow())
                throw std::runtime_error("Material GPU preview mesh failed");
        }
        mesh->setCurrentIndex(0);
        QCoreApplication::processEvents();
        if(!gpu->renderGpuNow())
            throw std::runtime_error("Preview sphere restore failed");
        if(qgetenv("NORTHSTAR_MATERIAL_TEXTURE_CHANNEL_GPU_QA")=="1") {
            QJsonObject channelGraph{
                {"nodes",QJsonArray{
                    QJsonObject{{"id","sample"},{"op","texture"},
                                {"slot","base_color"}}
                }},
                {"outputs",QJsonObject{
                    {"base_color","sample.rgba"},
                    {"roughness","sample.r"},
                    {"metallic","sample.g"},
                    {"emissive","sample.b"},
                    {"opacity","sample.a"}
                }}
            };
            auto channelMaterial=material;
            channelMaterial["graph"]=channelGraph;
            QString failure;
            if(!preview.stageForTest(channelMaterial,&failure))
                throw std::runtime_error(
                    "GPU Texture Sample channels staging failed: "+
                    failure.toStdString());
            preview.setMaterial(channelMaterial);
            auto const rev=preview.property("gpuRequestedRevision").toULongLong();
            QElapsedTimer clock;clock.start();
            while(preview.property("gpuLastDrawnRevision").toULongLong()<rev &&
                  clock.elapsed()<12000) {
                QCoreApplication::processEvents();QThread::msleep(10);
            }
            if(preview.property("gpuLastDrawnRevision").toULongLong()<rev ||
               preview.captureGpuNodePreview().isNull())
                throw std::runtime_error(
                    "Texture Sample channels did not render on native GPU");
            preview.setMaterial(material);
            auto const originalRevision=
                preview.property("gpuRequestedRevision").toULongLong();
            clock.restart();
            while(preview.property("gpuLastDrawnRevision").toULongLong()<
                  originalRevision && clock.elapsed()<12000) {
                QCoreApplication::processEvents();QThread::msleep(10);
            }
            if(preview.property("gpuLastDrawnRevision").toULongLong()<
               originalRevision)
                throw std::runtime_error(
                    "Native GPU channel QA did not restore original material");
            std::cout<<"Native GPU Texture Sample RGBA/R/G/B/A: PASS\n";
        }
        if(qgetenv("NORTHSTAR_MATERIAL_SCHEDULER_GPU_QA")=="1") {
            QToolButton control;
            QLabel queueStatus;
            northstarcpp::editor::MaterialGpuPreview worker(root);
            worker.setWindowFlags(Qt::Tool|Qt::FramelessWindowHint|
                                  Qt::WindowDoesNotAcceptFocus);
            worker.setAttribute(Qt::WA_ShowWithoutActivating,true);
            worker.setNodePreviewWorkerMode(true);
            worker.resize(370,500);
            worker.move(-30000,-30000);
            worker.show();
            worker.move(-30000,-30000);
            QCoreApplication::processEvents();
            auto const mainRevision=preview.property(
                "gpuRequestedRevision").toULongLong();
            northstarcpp::editor::MaterialNodeGpuPreviewScheduler scheduler(
                &editor,&worker,&control,&queueStatus,
                [&]{return material;},&preview,true,{},root);
            QElapsedTimer clock;
            clock.start();
            while((scheduler.active()||control.text()!="Refresh GPU Nodes") &&
                  clock.elapsed()<60000) {
                QCoreApplication::processEvents();
                QThread::msleep(10);
            }
            if(scheduler.active() || scheduler.renderedCount()<2 ||
               preview.property("gpuRequestedRevision").toULongLong()!=mainRevision ||
               editor.graph()!=graph)
                throw std::runtime_error(
                    "Independent GPU node scheduler failed: "+
                    queueStatus.text().toStdString());
            scheduler.requestUpdate();
            clock.restart();
            while((scheduler.active()||control.text()!="Refresh GPU Nodes") &&
                  clock.elapsed()<20000) {
                QCoreApplication::processEvents();
                QThread::msleep(10);
            }
            if(scheduler.active() || scheduler.cacheHitCount()<2)
                throw std::runtime_error(
                    "GPU node thumbnails were not reused from LRU cache");
            // Abort a real queued refresh, not just a dormant scheduler.
            scheduler.requestUpdate(true);
            QThread::msleep(380);
            QCoreApplication::processEvents();
            if(!scheduler.active())
                throw std::runtime_error("GPU cancellation QA never queued work");
            scheduler.cancel();
            if(scheduler.active())
                throw std::runtime_error("GPU scheduler cancellation did not stop");
            // A cancelled Vulkan/D3D12 fence may remain in flight. The next
            // batch must drain/discard it and still produce fresh GPU tiles.
            scheduler.requestUpdate();
            clock.restart();
            while((scheduler.active()||control.text()!="Refresh GPU Nodes") &&
                  clock.elapsed()<60000) {
                QCoreApplication::processEvents();QThread::msleep(10);
            }
            if(scheduler.active() || scheduler.renderedCount()<2 ||
               preview.property("gpuRequestedRevision").toULongLong()!=mainRevision)
                throw std::runtime_error("GPU scheduler did not recover after cancellation");
            std::cout<<"Isolated automatic GPU scheduler / cache / cancel: PASS\n";
            worker.close();
        }
        if(qgetenv("NORTHSTAR_MATERIAL_ATLAS_256_QA")=="1") {
            northstarcpp::editor::MaterialGpuThumbnailAtlas atlas;
            QImage fixture(160,110,QImage::Format_ARGB32);
            QSet<QString> seen;
            for(int i=0;i<256;++i) {
                fixture.fill(qRgb(i,255-i,(i*17)%256));
                auto const name=QString("gpu%1").arg(i);
                if(!atlas.insert(name,fixture))
                    throw std::runtime_error("Atlas rejected valid GPU tile");
                auto rect=atlas.tile(name);
                auto const key=QString::number(rect.x())+":"+
                               QString::number(rect.y());
                if(rect.width()!=160||rect.height()!=110||seen.contains(key))
                    throw std::runtime_error("Atlas tile collision/geometry");
                seen.insert(key);
            }
            if(atlas.tileCount()!=256 ||
               atlas.insert("overflow",fixture) ||
               atlas.storageBytes() > 24ll*1024*1024)
                throw std::runtime_error("Atlas capacity/budget invariant failed");
            std::cout<<"256 GPU-readback atlas slots: PASS bytes="
                     <<atlas.storageBytes()<<"\n";
        }
        if(qgetenv("NORTHSTAR_MATERIAL_256_GPU_QA")=="1") {
            // A genuinely connected 256-expression shader, not 256 dead
            // constants: every previous SSA result feeds the next stage.
            QJsonArray chain;
            chain.append(QJsonObject{
                {"id","n0"},{"op","parameter"},{"parameter","uv"}});
            for(int index=1;index<256;++index) {
                chain.append(QJsonObject{
                    {"id",QString("n%1").arg(index)},
                    {"op",index%3==0?"one_minus":"sine"},
                    {"a",QString("n%1").arg(index-1)}});
            }
            QJsonObject const graph256{
                {"nodes",chain},
                {"outputs",QJsonObject{{"base_color","n255"}}}};
            auto const bytes256=QJsonDocument(graph256).toJson(
                QJsonDocument::Compact).toStdString();
            QElapsedTimer cpuCompile;cpuCompile.start();
            auto const program=northstarcpp::compile_material_graph(bytes256);
            auto const compileMs=double(cpuCompile.nsecsElapsed())/1e6;
            if(chain.size()!=256||program.find("ns_g255")==std::string::npos)
                throw std::runtime_error("256 connected SSA nodes not compiled");
            auto stress=material;
            stress["graph"]=graph256;
            QString stageError;
            if(!preview.stageForTest(stress,&stageError))
                throw std::runtime_error("256-node GPU stage rejected: "+
                                          stageError.toStdString());
            preview.setMaterial(stress);
            auto const requested=preview.property(
                "gpuRequestedRevision").toULongLong();
            QElapsedTimer buildClock;buildClock.start();
            while(preview.property("gpuLastDrawnRevision").toULongLong()<
                  requested && buildClock.elapsed()<45000) {
                QCoreApplication::processEvents();
                QThread::msleep(10);
            }
            if(preview.property("gpuLastDrawnRevision").toULongLong()<requested ||
               !preview.gpuActive())
                throw std::runtime_error("256-node hardware shader failed: "+
                                          preview.diagnostic().toStdString());
            std::vector<double> frameMs;
            for(int sample=0;sample<12;++sample) {
                QElapsedTimer frame;frame.start();
                if(!gpu->renderGpuNow())
                    throw std::runtime_error("256-node GPU frame failed");
                frameMs.push_back(double(frame.nsecsElapsed())/1e6);
            }
            std::sort(frameMs.begin(),frameMs.end());
            const auto p95=frameMs[10];
            std::cout<<"256 ACTIVE SSA GPU: PASS compiler_ms="<<compileMs
                     <<" shader_bytes="<<program.size()
                     <<" pipeline_to_first_draw_ms="<<buildClock.elapsed()
                     <<" cpu_submit_p50_ms="<<frameMs[5]
                     <<" cpu_submit_p95_ms="<<p95;
            if(auto timing=gpu->gpuFrameTiming();timing && timing->valid)
                std::cout<<" sampled_gpu_frame_ms="<<timing->total_gpu_ms;
            std::cout<<"\n";
            preview.setMaterial(material);
            auto const restoreRevision=preview.property(
                "gpuRequestedRevision").toULongLong();
            buildClock.restart();
            while(preview.property("gpuLastDrawnRevision").toULongLong()<
                  restoreRevision && buildClock.elapsed()<15000) {
                QCoreApplication::processEvents();QThread::msleep(10);
            }
            if(preview.property("gpuLastDrawnRevision").toULongLong()<
               restoreRevision)
                throw std::runtime_error("GPU QA failed to restore authored graph");
        }
        if(qgetenv("NORTHSTAR_MATERIAL_NODE_GPU_QA")=="1") {
            QToolButton bakeButton;
            QLabel bakeStatus;
            // The baker must use the real native GPU viewport and immutable
            // temporary graph documents; no shader simulation or QPainter
            // expression renderer is accepted.
            northstarcpp::editor::MaterialNodeGpuPreviewBaker baker(
                &editor,&preview,&bakeButton,&bakeStatus,
                [&]{return material;},
                [&]{preview.setMaterial(material);},
                &preview);
            bakeButton.click();
            QElapsedTimer completion;
            completion.start();
            while(bakeButton.text()=="Cancel GPU Queue" &&
                  completion.elapsed()<30000) {
                QCoreApplication::processEvents();
                QThread::msleep(10);
            }
            if(bakeButton.text()=="Cancel GPU Queue" ||
               !bakeStatus.text().contains("GPU expressions:"))
                throw std::runtime_error(
                    "Native GPU node preview baker did not complete: "+
                    bakeStatus.text().toStdString());
            unsigned captured=0,atlased=0;
            for(auto const* raw:canvas->scene()->items()) {
                auto* card=dynamic_cast<
                    northstarcpp::editor::material_visual::ExpressionCard*>(
                        const_cast<QGraphicsItem*>(raw));
                if(card&&card->hasGpuExpressionPreview())++captured;
                if(card&&card->gpuPreviewUsesAtlas())++atlased;
            }
            if(captured<2 || atlased<2 || editor.graph()!=graph)
                throw std::runtime_error(
                    "Material node GPU thumbnails missing or graph changed");
            std::cout<<"Native GPU per-expression thumbnails: "
                     <<captured<<" PASS\n";
        }
        if(qgetenv("NORTHSTARCPP_MATERIAL_TIMING")=="1") {
            auto const report=gpu->gpuMaterialTiming();
            if(!report || !report->scope_count ||
               !report->timestamp_frequency_hz)
                throw std::runtime_error("Material GPU draw query unavailable");
            auto const& first=report->scopes[0];
            if(!first.valid || !first.material_id_hash ||
               !first.pso_variant_hash || !first.vertex_count ||
               first.gpu_ms<0.)
                throw std::runtime_error("Invalid material GPU batch sample");
            auto* button=preview.findChild<QPushButton*>(
                "materialPreviewSampleDrawGpu");
            auto* label=preview.findChild<QLabel*>(
                "materialPreviewDrawGpuStats");
            if(!button||!label)
                throw std::runtime_error("Material GPU draw controls missing");
            button->click();
            if(!label->text().contains("measured batches"))
                throw std::runtime_error("Material GPU draw UI not populated");
            std::cout<<"Material GPU draw: "<<first.gpu_ms<<"ms"
                     <<" batch "<<first.batch_index
                     <<" vertices "<<first.vertex_count
                     <<" VFS ID "<<first.material_id_hash<<std::endl;
        }
        if(qgetenv("NORTHSTARCPP_MATERIAL_TIMING_BENCH")=="1") {
            if(qgetenv("NORTHSTARCPP_MATERIAL_TIMING")!="1")
                throw std::runtime_error(
                    "Enable NORTHSTARCPP_MATERIAL_TIMING before GPU A/B");
            std::vector<double> durations;
            durations.reserve(64);
            std::uint64_t expectedMaterial=0,expectedPso=0;
            unsigned expectedVertices=0;
            for(int frame=0;frame<72;++frame) {
                if(!gpu->renderGpuNow())
                    throw std::runtime_error("GPU material A/B draw failed");
                auto sample=gpu->gpuMaterialTiming();
                if(!sample || !sample->valid || !sample->scope_count ||
                   !sample->timestamp_frequency_hz)
                    throw std::runtime_error("GPU material A/B sample missing");
                auto const& row=sample->scopes[0];
                if(!row.valid || !std::isfinite(row.gpu_ms) ||
                   row.gpu_ms<=0.0 || !row.material_id_hash ||
                   !row.pso_variant_hash || !row.vertex_count)
                    throw std::runtime_error("Invalid GPU material A/B timestamp");
                if(frame==0) {
                    expectedMaterial=row.material_id_hash;
                    expectedPso=row.pso_variant_hash;
                    expectedVertices=row.vertex_count;
                }else if(expectedMaterial!=row.material_id_hash ||
                         expectedPso!=row.pso_variant_hash ||
                         expectedVertices!=row.vertex_count ||
                         row.batch_index!=0)
                    throw std::runtime_error(
                        "Material, PSO, or geometry changed during GPU A/B");
                if(frame>=8)durations.push_back(row.gpu_ms);
            }
            if(durations.size()!=64)
                throw std::runtime_error("GPU A/B did not collect 64 samples");
            std::sort(durations.begin(),durations.end());
            auto percentile=[&](double fraction) {
                auto at=fraction*double(durations.size()-1);
                auto lower=std::size_t(at);
                auto upper=std::min(lower+1,durations.size()-1);
                return durations[lower]+(durations[upper]-durations[lower])*
                    (at-double(lower));
            };
            auto const p50=percentile(.5),p95=percentile(.95),
                       p99=percentile(.99);
            auto const backend=QString::fromLatin1(
                qgetenv("NORTHSTARCPP_RENDER_PROVIDER"));
            std::cout<<"GPU per-material draw n=64 provider="
                     <<backend.toStdString()<<" p50="<<p50
                     <<"ms p95="<<p95<<"ms p99="<<p99
                     <<"ms vertex_count="<<expectedVertices<<std::endl;
            if(auto const dir=qgetenv("NORTHSTAR_MATERIAL_DRAW_BENCH_DIR");
               !dir.isEmpty()) {
                if(backend!="vulkan" && backend!="d3d12")
                    throw std::runtime_error(
                        "Explicit renderer required for GPU draw A/B export");
                QDir folder(QString::fromUtf8(dir));
                if(!folder.exists() &&
                   !QDir().mkpath(folder.absolutePath()))
                    throw std::runtime_error("Cannot create GPU draw A/B folder");
                QJsonArray raw;
                for(double value:durations)raw.append(value);
                QJsonObject result{
                    {"provider",backend},{"scope","opaque-authored-gbuffer-draw"},
                    {"sample_count",64},{"warmup_frames",8},
                    {"gpu_draw_p50_ms",p50},{"gpu_draw_p95_ms",p95},
                    {"gpu_draw_p99_ms",p99},
                    {"material_id_hash",QString::number(expectedMaterial,16)},
                    {"pso_variant_hash",QString::number(expectedPso,16)},
                    {"vertex_count",int(expectedVertices)},
                    {"gpu_draw_ms_sorted",raw},
                    {"limitation","timestamps bracket a draw command; includes "
                        "query overhead, not the exclusive shader ALU cost"}
                };
                QSaveFile output(folder.filePath("material_draw_"+backend+".json"));
                auto bytes=QJsonDocument(result).toJson(QJsonDocument::Indented);
                if(!output.open(QIODevice::WriteOnly) ||
                   output.write(bytes)!=bytes.size() ||
                   !output.commit())
                    throw std::runtime_error("Unable to write GPU draw A/B report");
            }
        }
        // This is a readback of device timestamps, not CPU draw time.
        auto* sampleButton=preview.findChild<QPushButton*>(
            "materialPreviewSampleGpuTiming");
        auto* hardwareLabel=preview.findChild<QLabel*>(
            "materialPreviewGpuTimingStats");
        if(!sampleButton || !hardwareLabel)
            throw std::runtime_error("GPU timing UI controls are missing");
        sampleButton->click();
        if(!hardwareLabel->text().startsWith("GPU frame:") &&
           !hardwareLabel->text().contains("unavailable"))
            throw std::runtime_error("GPU timestamp readback had no result");
        if(auto const dir=qgetenv("NORTHSTAR_MATERIAL_QA_CAPTURE_DIR");
           !dir.isEmpty()) {
            auto const provider=QString::fromLatin1(
                qgetenv("NORTHSTARCPP_RENDER_PROVIDER"));
            if(provider!="d3d12" && provider!="vulkan")
                throw std::runtime_error("Explicit GPU provider required for A/B QA");
            QString const destination=QString::fromUtf8(dir);
            // Layout additions in Material Editor must never change the
            // screenshot test viewport resolution. Recreate the former
            // 618x413 GPU capture geometry before comparing hashes/pixels.
            for(int attempts=0;attempts<3 && gpu->height()!=413;++attempts) {
                preview.resize(preview.width(),
                               preview.height()+413-gpu->height());
                QCoreApplication::processEvents();
            }
            if(gpu->height()!=413)
                throw std::runtime_error(
                    "GPU capture viewport could not be fixed at 413px");
            if(!QDir().mkpath(destination))
                throw std::runtime_error("Unable to create A/B capture directory");
            for(int frame=0;frame<3;++frame) {
                if(!gpu->renderGpuNow())
                    throw std::runtime_error("GPU capture warm-up failed");
                QCoreApplication::processEvents();
            }
            auto const frame=gpu->captureRenderedFrame();
            if(frame.isNull() || frame.width()<16 || frame.height()<16)
                throw std::runtime_error("Native GPU capture yielded no pixels");
            QString const image=QDir(destination).filePath(
                "material_"+provider+".png");
            if(!frame.save(image,"PNG"))
                throw std::runtime_error("Unable to save GPU pixel capture");
            QJsonObject report{
                {"provider",provider},{"width",frame.width()},
                {"height",frame.height()},
                {"image",QFileInfo(image).fileName()},
                {"gpu_timestamp_valid",false}
            };
            if(auto const stats=gpu->gpuFrameTiming();stats && stats->valid) {
                report["gpu_timestamp_valid"]=true;
                report["gpu_frame_ms"]=stats->total_gpu_ms;
                report["gpu_opaque_ms"]=stats->opaque_gpu_ms;
                report["gpu_deferred_ms"]=stats->deferred_gpu_ms;
                report["gpu_postfx_ms"]=stats->postfx_gpu_ms;
                report["gpu_hud_ms"]=stats->hud_gpu_ms;
                report["gpu_timestamp_frequency_hz"]=
                    double(stats->gpu_timestamp_frequency_hz);
            }
            QFile output(QDir(destination).filePath(
                "material_"+provider+".json"));
            if(!output.open(QIODevice::WriteOnly) ||
               output.write(QJsonDocument(report).toJson())<0)
                throw std::runtime_error("Unable to save GPU timing capture metadata");
            output.close();
            std::cout<<"Hardware A/B GPU capture "+provider.toStdString()
                     <<": "<<frame.width()<<"x"<<frame.height()<<std::endl;
        }
        // Render one intermediate expression through the genuine GPU
        // material pipeline; never overwrite the authored graph on disk.
        auto const isolatedJson=northstarcpp::material_graph_node_preview_document(
            QJsonDocument(graph).toJson(QJsonDocument::Compact).toStdString(),
            "tint");
        auto const isolated=QJsonDocument::fromJson(
            QByteArray::fromStdString(isolatedJson));
        if(!isolated.isObject() ||
           isolated.object().value("outputs").toObject().size()!=1)
            throw std::runtime_error("Invalid node-only GPU graph");
        auto debugMaterial=material;
        debugMaterial["graph"]=isolated.object();
        if(!preview.stageForTest(debugMaterial,&reason))
            throw std::runtime_error("Node GPU staging rejected: "+
                                     reason.toStdString());
        preview.setMaterial(debugMaterial);
        QCoreApplication::processEvents();
        if(!gpu->renderGpuNow())
            throw std::runtime_error("Node-only expression GPU draw failed");
        auto const diskMaterial=ma::load_descriptor(
            root,"Materials/FunctionGpu.ymat");
        if(diskMaterial.value("graph").toObject().value("outputs")
               .toObject().value("base_color").toString()!="call")
            throw std::runtime_error("Node GPU preview overwrote authored YMAT");
        // Three extended PBR channels are wired through the actual
        // D3D12/Vulkan GBuffer V2 shader macro contract.
        auto extendedGraph=graph;
        auto extendedOutputs=extendedGraph.value("outputs").toObject();
        extendedOutputs["ambient_occlusion"]="tint";
        extendedOutputs["clearcoat"]="tint";
        extendedOutputs["sheen"]="tint";
        extendedOutputs["normal"]="tint";
        extendedGraph["outputs"]=extendedOutputs;
        auto extendedMaterial=material;
        extendedMaterial["graph"]=extendedGraph;
        if(!preview.stageForTest(extendedMaterial,&reason))
            throw std::runtime_error("Extended GBuffer material rejected: "+
                                     reason.toStdString());
        preview.setMaterial(extendedMaterial);
        auto const expected=preview.property("gpuRequestedRevision").toULongLong();
        QElapsedTimer shaderWait;
        shaderWait.start();
        while(preview.property("gpuLastDrawnRevision").toULongLong()<expected &&
              shaderWait.elapsed()<12000) {
            QCoreApplication::processEvents();
            QThread::msleep(12);
        }
        if(preview.property("gpuLastDrawnRevision").toULongLong()<expected)
            throw std::runtime_error(
                "Extended PBR/Normal shader not drawn by GPU: "+
                preview.diagnostic().toStdString());
        if(!gpu->renderGpuNow())
            throw std::runtime_error("Extended PBR/Normal shader GPU draw failed");
        // Opt-in real GPU shader stress for >16 KiB SSA programs. The same
        // 239-node typed DAG and shader source are run under D3D12/Vulkan.
        if(qgetenv("NORTHSTAR_MATERIAL_STRESS_IR")=="1") {
            QJsonArray nodes;
            QString accumulator;
            for(int i=0;i<80;++i) {
                auto const v=QString("v%1").arg(i);
                auto const d=QString("d%1").arg(i);
                auto const a=QString("a%1").arg(i);
                nodes.append(QJsonObject{
                    {"id",v},{"op","color"},
                    {"value",QJsonArray{
                        0.10123+i*0.00913,0.20234+i*0.00831,
                        0.30345+i*0.00711,0.40456+i*0.00313}}
                });
                nodes.append(QJsonObject{
                    {"id",d},{"op","dot"},{"a",v},{"b",v}
                });
                if(!accumulator.isEmpty()) {
                    nodes.append(QJsonObject{
                        {"id",a},{"op","add"},
                        {"a",accumulator},{"b",d}
                    });
                    accumulator=a;
                }else accumulator=d;
            }
            QJsonObject const graphIr{
                {"nodes",nodes},{"outputs",QJsonObject{{"roughness",accumulator}}}
            };
            auto const sourceIr=QJsonDocument(graphIr).toJson(QJsonDocument::Compact);
            auto const hlslIr=northstarcpp::compile_material_graph(
                sourceIr.toStdString());
            if(hlslIr.size()<=16384||hlslIr.size()>65536)
                throw std::runtime_error("GPU SSA stress fixture not >16 KiB");
            auto stress=material;
            stress["graph"]=graphIr;
            if(!preview.stageForTest(stress,&reason))
                throw std::runtime_error("GPU SSA staging rejected: "+
                                         reason.toStdString());
            preview.setMaterial(stress);
            auto const desired=preview.property(
                "gpuRequestedRevision").toULongLong();
            QElapsedTimer irTimer;
            irTimer.start();
            while(preview.property("gpuLastDrawnRevision").toULongLong()<desired
                  && irTimer.elapsed()<20000) {
                QCoreApplication::processEvents();
                QThread::msleep(10);
            }
            if(preview.property("gpuLastDrawnRevision").toULongLong()<desired
               ||!gpu->renderGpuNow())
                throw std::runtime_error("GPU SSA shader did not render: "+
                                         preview.diagnostic().toStdString());
            std::cout<<"Native GPU SSA >16 KiB "<<hlslIr.size()
                     <<" bytes 239 DAG nodes: PASS\n";
        }
        preview.setMaterial(material); // original graph for hot-reload QA
        QCoreApplication::processEvents();
        auto persist=[&](QByteArray const& content) {
            QSaveFile output(dir.path()+"/MaterialFunctions/Multiply.material-function.json");
            if(!output.open(QIODevice::WriteOnly) ||
               output.write(content)!=content.size() || !output.commit())
                throw std::runtime_error("Cannot atomically edit Material Function QA fixture");
        };
        QByteArray invalid=bytes;
        invalid.replace("\"type\":\"vector4\"","\"type\":\"scalar\"");
        if(invalid==bytes)
            throw std::runtime_error("Failed to generate invalid Material Function");
        persist(invalid);
        QElapsedTimer timer;
        timer.start();
        while(!preview.diagnostic().contains("Graph compiler rejected") &&
              timer.elapsed()<8000) {
            QCoreApplication::processEvents();
            QThread::msleep(12);
        }
        if(!preview.diagnostic().contains("Graph compiler rejected") ||
           !preview.gpuActive())
            throw std::runtime_error("Function edit did not report an error "
                                     "while preserving the active GPU preview");
        persist(bytes);
        timer.restart();
        while(!preview.diagnostic().contains("Live GPU PBR preview") &&
              timer.elapsed()<8000) {
            QCoreApplication::processEvents();
            QThread::msleep(12);
        }
        if(!preview.diagnostic().contains("Live GPU PBR preview") ||
           !gpu->renderGpuNow())
            throw std::runtime_error("Material Function preview did not recover "
                                     "after correcting a shader error");
        // Preflight telemetry reports actual measured CPU compile work.
        // Re-submitting the same descriptor must not enqueue another job.
        auto* preflight=preview.findChild<QLabel*>("materialPreviewCompileStats");
        if(!preflight || !preflight->text().contains("CPU graph preflight"))
            throw std::runtime_error("Measured graph preflight stats missing");
        // Wait for outstanding function-file watcher and debounce work.
        // Otherwise a previous invalidated job could increment this counter
        // after we read it, falsely implying an identical descriptor compiled.
        QElapsedTimer stable;
        QElapsedTimer elapsed;
        stable.start();elapsed.start();
        auto last=preview.property("preflightBuilds").toULongLong();
        while(elapsed.elapsed()<4000) {
            QCoreApplication::processEvents();
            QThread::msleep(15);
            auto const next=preview.property("preflightBuilds").toULongLong();
            if(next!=last || preview.property("preflightInFlight").toBool() ||
               preflight->text().contains("compiling")) {
                last=next;
                stable.restart();
            }
            if(stable.elapsed()>=350)break;
        }
        if(stable.elapsed()<350)
            throw std::runtime_error("CPU graph preflight failed to reach idle");
        auto const before=preview.property("preflightBuilds").toULongLong();
        if(before==0)
            throw std::runtime_error("CPU preflight never executed");
        preview.setMaterial(material);
        QCoreApplication::processEvents();
        if(preview.property("preflightBuilds").toULongLong()!=before)
            throw std::runtime_error("Identical material spawned redundant CPU compile");
        // Validate the newly supported UE-style expressions through the
        // REAL GPU material preview, not just text HLSL generation. The
        // scratch material must not modify the project YMAT.
        auto advanced=material;
        advanced["graph"]=QJsonObject{
            {"nodes",QJsonArray{
                QJsonObject{{"id","tint"},{"op","color"},
                    {"value",QJsonArray{0.3,0.4,0.8,1.0}}},
                QJsonObject{{"id","scalar"},{"op","scalar"},{"value",0.45}},
                QJsonObject{{"id","sub"},{"op","subtract"},
                    {"a","tint"},{"b","scalar"}},
                QJsonObject{{"id","pow"},{"op","power"},
                    {"a","sub"},{"b","scalar"}},
                QJsonObject{{"id","frac"},{"op","frac"},{"a","pow"}},
                QJsonObject{{"id","sin"},{"op","sine"},{"a","frac"}},
                QJsonObject{{"id","clamp"},{"op","clamp"},
                    {"a","sin"},{"b","scalar"},{"t","tint"}},
                QJsonObject{{"id","axis_a"},{"op","vector3"},
                    {"value",QJsonArray{0.2,0.6,0.9}}},
                QJsonObject{{"id","axis_b"},{"op","vector3"},
                    {"value",QJsonArray{0.8,0.1,0.3}}},
                QJsonObject{{"id","cross"},{"op","cross"},
                    {"a","axis_a"},{"b","axis_b"}},
                QJsonObject{{"id","len"},{"op","length"},{"a","cross"}},
                QJsonObject{{"id","dist"},{"op","distance"},
                    {"a","axis_a"},{"b","axis_b"}},
                QJsonObject{{"id","step"},{"op","step"},
                    {"a","len"},{"b","dist"}},
                QJsonObject{{"id","smooth"},{"op","smoothstep"},
                    {"a","scalar"},{"b","len"},{"t","step"}},
                QJsonObject{{"id","final"},{"op","multiply"},
                    {"a","clamp"},{"b","smooth"}}
            }},
            {"outputs",QJsonObject{{"base_color","final"}}}
        };
        if(!preview.stageForTest(advanced,&reason))
            throw std::runtime_error("Advanced GPU math graph rejected: "+
                                     reason.toStdString());
        auto const mathBefore=preview.property("preflightBuilds").toULongLong();
        preview.setMaterial(advanced);
        QElapsedTimer mathTimer;
        mathTimer.start();
        while(mathTimer.elapsed()<5000) {
            QCoreApplication::processEvents();
            if(preview.property("preflightBuilds").toULongLong()>mathBefore &&
               !preview.property("preflightInFlight").toBool() &&
               mathTimer.elapsed()>350)break;
            QThread::msleep(16);
        }
        if(preview.property("preflightBuilds").toULongLong()<=mathBefore)
            throw std::runtime_error("Advanced math graph GPU preflight did not execute");
        if(!preview.gpuActive() || !gpu->renderGpuNow() ||
           !preview.diagnostic().contains("Live GPU PBR preview"))
            throw std::runtime_error("Advanced math graph failed hardware GPU preview: "+
                                     preview.diagnostic().toStdString());
        if(qgetenv("NORTHSTAR_MATERIAL_GPU_BENCH")=="1") {
            auto* button=preview.findChild<QPushButton*>(
                "materialPreviewBenchmarkGpu");
            auto* label=preview.findChild<QLabel*>(
                "materialPreviewGpuBenchmarkStats");
            if(!button||!label)
                throw std::runtime_error(
                    "Multi-frame hardware GPU benchmark UI missing");
            button->click();
            QElapsedTimer benchmarkDeadline;
            benchmarkDeadline.start();
            while(!button->isEnabled()&&benchmarkDeadline.elapsed()<12000) {
                QCoreApplication::processEvents();
                QThread::msleep(8);
            }
            auto const n=preview.property(
                "materialGpuBenchmarkSamples").toInt();
            if(!button->isEnabled()||n<48||
               !label->text().contains("p50/p95/p99"))
                throw std::runtime_error(
                    "GPU benchmark failed or insufficient hardware samples: "+
                    label->text().toStdString());
            std::cout<<"Native GPU benchmark (scene-level) "
                     <<label->text().toStdString()<<std::endl;
        }
        // End-to-end hardware verification for the UE-style attribute
        // lowering path (Make / Blend / Get / Layer Stack / Static Switch).
        // This remains a scratch material: original YMAT is never written.
        auto const attributesGraph=QJsonObject{
            {"nodes",QJsonArray{
                QJsonObject{{"id","baseColor"},{"op","color"},
                            {"value",QJsonArray{0.85,0.18,0.18,1.}}},
                QJsonObject{{"id","topColor"},{"op","color"},
                            {"value",QJsonArray{0.12,0.21,0.85,1.}}},
                QJsonObject{{"id","weight"},{"op","scalar"},{"value",0.4}},
                QJsonObject{{"id","rough"},{"op","scalar"},{"value",0.6}},
                QJsonObject{{"id","baseAttr"},{"op","make_attributes"},
                            {"base_color","baseColor"},{"roughness","rough"}},
                QJsonObject{{"id","topAttr"},{"op","make_attributes"},
                            {"base_color","topColor"}},
                QJsonObject{{"id","blend"},{"op","blend_attributes"},
                            {"a","baseAttr"},{"b","topAttr"},{"t","weight"}},
                QJsonObject{{"id","stack"},{"op","layer_stack"},
                            {"layers",QJsonArray{
                                 QJsonObject{{"node","baseAttr"}},
                                 QJsonObject{{"node","blend"},{"mask","weight"}}}}},
                QJsonObject{{"id","choice"},{"op","static_switch"},
                            {"parameter","UseLayers"},{"value",true},
                            {"a","stack"},{"b","topAttr"}},
                QJsonObject{{"id","extract"},{"op","get_attribute"},
                            {"a","choice"},{"attribute","roughness"}}
            }},
            {"outputs",QJsonObject{{"material_attributes","choice"},
                                   {"metallic","extract"}}}
        };
        auto attributeMaterial=material;
        attributeMaterial["graph"]=attributesGraph;
        if(!preview.stageForTest(attributeMaterial,&reason))
            throw std::runtime_error("Material Attribute GPU graph rejected: "+
                                     reason.toStdString());
        preview.setMaterial(attributeMaterial);
        auto const attributeRevision=preview.property(
            "gpuRequestedRevision").toULongLong();
        QElapsedTimer attributeDeadline;
        attributeDeadline.start();
        while(preview.property("gpuLastDrawnRevision").toULongLong()<
              attributeRevision && attributeDeadline.elapsed()<13000) {
            QCoreApplication::processEvents();
            QThread::msleep(12);
        }
        if(preview.property("gpuLastDrawnRevision").toULongLong()<
           attributeRevision || !gpu->renderGpuNow())
            throw std::runtime_error("Material Attributes not rendered on hardware GPU: "+
                                     preview.diagnostic().toStdString());
        std::cout<<"Material Attributes / Layers / Static Switch GPU: PASS\n";
        std::cout<<"Material Graph advanced expressions hardware GPU: PASS\n";
        std::cout<<"Material Graph GPU preflight telemetry and deduplication: PASS\n";
        std::cout<<"Material Function Qt/VFS/GPU hot-reload and recovery: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"Material Function Qt/VFS/GPU staging: FAIL: "
                 <<e.what()<<"\n";
        return 1;
    }
}
