#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "qt_editor_window.hpp"
#include "qt_scene_loading_dialog.hpp"
#include <QThread>
#include "qt_editor_window_paths.hpp"
#include "qt_native_ui_preview.hpp"
#include "../shared/startup_report.hpp"
#include "../shared/crash_handler.hpp"
#include "../shared/console_diagnostics.hpp"
#include <northstarcpp/logger.hpp>
#include "qt_editor_viewport.hpp"
#include "qt_editor_viewport_stress.hpp"
#include "qt_content_browser.hpp"
#include "qt_editor_script_console.hpp"
#include "content_browser/qt_nsp_icons.hpp"
#include <QDockWidget>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QPushButton>
#include <QGroupBox>
#include <QFormLayout>
#include <QAction>
#include <QSignalBlocker>
#include <QToolButton>
#include "qt_camera_studio.hpp"
#include <northstarcpp/camera.hpp>
#include "qt_material_gpu_preview.hpp"
#include "qt_material_graph_editor.hpp"
#include "qt_material_authoring.hpp"
#include "qt_material_instances.hpp"
#include <northstarcpp/editor_asset_catalog.hpp>
#include <northstarcpp/material.hpp>
#include <northstarcpp/assets.hpp>
#include <QApplication>
#include <QScreen>
#include <QPixmap>
#include "qt_menu_theme.hpp"
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QStatusBar>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsItem>
#include <QGraphicsRectItem>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QDialog>
#include <QFile>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <string_view>
#include <stdexcept>
#include <QTimer>
#include <iostream>
#include <sstream>
#include <cstdlib>
#include <memory>
int run_material_function_smoke();
static int run_editor(int argc,char** argv,
    northstarcpp::diagnostics::StartupReport& startup,
    northstarcpp::Logger* logger) {
    auto app=startup.measure("qt.application", [&] {
        return std::make_unique<QApplication>(argc,argv);
    });
    northstarcpp::editor::ensure_northstar_qt_icons();
    app->setApplicationName("NorthStar Qt Editor");
    app->setOrganizationName("Kayla's Systems");
    northstarcpp::editor::installMenuTheme(
        *app,northstarcpp::editor::MenuTheme::Dark);
    QCommandLineParser parser;
    parser.setApplicationDescription("Cross-platform Qt 6 NorthStar editor shell");
    parser.addHelpOption();
    QCommandLineOption scene({"s","scene"},"Scene file to open (.nscn/.nscene).","file");
    QCommandLineOption project({"p","project"},
        "NorthStar project directory (identified by northstarcpp.project.json).","folder");
    QCommandLineOption smoke("smoke","Run dock/scene/binary/asset-drop smoke.");
    QCommandLineOption viewportStressSmoke("viewport-stress-smoke",
        "Benchmark 14k objects and 14k components while navigating the CPU viewport.");
    QCommandLineOption loaderSpinnerSmoke("loader-spinner-smoke",
        "Verify the embedded NorthStar loading spinner animates between Qt frames.");
    QCommandLineOption loaderIsolationSmoke("loader-isolation-smoke",
        "Ensure independent loader GUI continues while editor main thread blocks.");
    QCommandLineOption scriptConsoleSmoke("editor-script-console-smoke",
        "Execute isolated editor JavaScript, check default-deny and read grants.");
    QCommandLineOption placeActorsSmoke("place-actors-smoke",
        "Validate Place Actors catalog, camera/light ECS and viewport drag/drop.");
    QCommandLineOption nativeUiSmoke("native-ui-smoke",
        "Open engine.ui.native preview, render RGBA and dispatch a mouse click.");
    QCommandLineOption cefOutlinerSmoke("cef-outliner-smoke",
        "Run CEF World Outliner within the actual Qt Editor host.");
    QCommandLineOption prefabGpuSmoke("visual-prefab-gpu-smoke",
        "Validate a saved visual prefab on real GPU with mouse picking and DPI.");
    QCommandLineOption gpuSmoke("gpu-smoke",
        "Render one real engine.render GPU frame inside Qt native viewport.");
    QCommandLineOption mouseLookSmoke("mouse-look-smoke",
        "Verify Qt RMB fly and LMB orbit camera mouse look directions.");
    QCommandLineOption smokeOutput("smoke-output",
        "Save a valid binary scene at FILE for packaged-editor smoke.", "file");
    QCommandLineOption materialPreviewGpuSmoke("material-preview-gpu-smoke",
        "Render the isolated authored PBR material on the real engine.render surface.");
    QCommandLineOption materialInstanceSmoke("material-instance-smoke",
        "Test material instance inheritance, atomic save and cycle rejection.");
    QCommandLineOption materialGraphSmoke("material-graph-smoke",
        "Test Material Graph authoring, compilation and isolated GPU asset staging.");
    QCommandLineOption functionSmoke("material-function-smoke",
        "Run Material Function typed GUI/VFS/GPU preview end-to-end regression.");
    QCommandLineOption cameraStudioSmoke("camera-studio-smoke",
        "Verify Camera Studio project VFS presets, UI preview and atomic saving.");
    QCommandLineOption contentDockSmoke("content-dock-smoke",
        "Verify the project-bound ContentBrowser embedded in the Qt Editor dock.");
    QCommandLineOption engineSharedSmoke("engine-shared-content-smoke",
        "Check shared engine asset discovery and Content Browser indexing.");
    QCommandLineOption inspectorLayoutSmoke("inspector-layout-smoke",
        "Verify Details dock scrolls and never overlaps Content Browser at small sizes.");
    QCommandLineOption embeddedGameSmoke("embedded-game-smoke",
        "Test native Player HWND embedding, Escape IPC and Editor workspace restoration.");
    QCommandLineOption embeddedRenderSmoke("embedded-render-smoke",
        "Run a real WARP Player scene in the full Editor overlay and Escape back.");
    QCommandLineOption focusContentBrowser("focus-content-browser",
        "Show and focus the project Content Browser dock in Qt Editor.");
    QCommandLineOption captureProjectThumbnail("capture-project-thumbnail",
        "Capture a real GPU scene preview into project_thumbnail.png and exit.");
    QCommandLineOption qaCaptureEditor("qa-capture-editor",
        "Capture the actual Qt Editor window using isolated QA settings.",
        "filename");
    QCommandLineOption playerCheck("player-check",
        "Verify installed Player can load a scene authored by this editor.");
    QCommandLineOption pawnGuiSmoke("pawn-switch-gui-smoke",
        "Exercise two Player Blueprint Pawns, auto-possess GUI, Undo/Redo and controller.");
    parser.addOption(scene);
    parser.addOption(project);
    parser.addOption(smoke);
    parser.addOption(viewportStressSmoke);
    parser.addOption(loaderSpinnerSmoke);
    parser.addOption(loaderIsolationSmoke);
    parser.addOption(scriptConsoleSmoke);
    parser.addOption(placeActorsSmoke);
    parser.addOption(nativeUiSmoke);
    parser.addOption(cefOutlinerSmoke);
    parser.addOption(gpuSmoke);
    parser.addOption(prefabGpuSmoke);
    parser.addOption(mouseLookSmoke);
    parser.addOption(smokeOutput);
    parser.addOption(playerCheck);
    parser.addOption(pawnGuiSmoke);
    parser.addOption(qaCaptureEditor);
    parser.addOption(captureProjectThumbnail);
    parser.addOption(materialGraphSmoke);
    parser.addOption(functionSmoke);
    parser.addOption(cameraStudioSmoke);
    parser.addOption(contentDockSmoke);
    parser.addOption(engineSharedSmoke);
    parser.addOption(inspectorLayoutSmoke);
    parser.addOption(embeddedGameSmoke);
    parser.addOption(embeddedRenderSmoke);
    parser.addOption(focusContentBrowser);
    parser.addOption(materialInstanceSmoke);
    parser.addOption(materialPreviewGpuSmoke);
    startup.measure("qt.arguments", [&] {parser.process(*app);});
    if(parser.isSet(loaderIsolationSmoke)) {
        northstarcpp::editor::QtSceneLoadingDialog dialog("NorthStar IPC QA");
        dialog.configureStages(8);
        if(!dialog.startIsolated()) {
            std::cout<<"NorthStar isolated loader: FAIL (host unavailable)"<<std::endl;
            return 64;
        }
        dialog.advance(1,"Decoding map",
                       "Main GUI thread will block during scene decode.");
        // Saturate one CPU core with synchronous editor work; no Qt events
        // are processed here. The helper must still animate independently.
        QElapsedTimer cpuLoad;
        cpuLoad.start();
        volatile std::uint32_t work=1;
        while(cpuLoad.elapsed()<650)
            work=work*1664525U+1013904223U;
        Q_UNUSED(work);
        auto const ticksA=dialog.isolatedAnimationTicks();
        auto const ackA=dialog.isolatedAcknowledgedRevision();
        dialog.advance(3,"Updating scene components",
                       "Heavy synchronous world activation in progress.");
        QThread::msleep(650);
        auto const ticksB=dialog.isolatedAnimationTicks();
        auto const ackB=dialog.isolatedAcknowledgedRevision();
        auto const passed=ticksA>=3 && ticksB>ticksA+5 &&
                          ackA>=2 && ackB>=3;
        dialog.finishIsolated();
        std::cout<<"NorthStar isolated loader: "
                 <<(passed?"PASS":"FAIL")
                 <<" ticks="<<ticksA<<"->"<<ticksB
                 <<" ack="<<ackA<<"->"<<ackB
                 <<std::endl;
        return passed?0:65;
    }
    if(parser.isSet(loaderSpinnerSmoke)) {
        northstarcpp::editor::QtSceneLoadingDialog dialog("NorthStar Loader QA");
        dialog.show();
        dialog.advance(1,"Loading scene","Checking active loading animation.");
        auto* spinner=dialog.findChild<QWidget*>("northstarLoadingSpinner");
        bool animated=false;
        if(spinner) {
            QImage const first=spinner->grab().toImage();
            QEventLoop qtFrames;
            QTimer::singleShot(190,&qtFrames,&QEventLoop::quit);
            qtFrames.exec();
            QImage const second=spinner->grab().toImage();
            animated=!first.isNull() && !second.isNull() && first!=second;
        }
        dialog.close();
        std::cout<<"NorthStar loader spinner animation: "
                 <<(animated?"PASS":"FAIL")<<std::endl;
        return animated?0:63;
    }
    // GPU function QA owns its own isolated preview widget. Constructing a
    // complete QtEditorWindow starts unrelated async Asset Browser scans;
    // their VFS/NEF8 work can race GPU acceptance and mask its real result.
    // Run the focused test without those background subsystems or project
    // settings, while preserving the normal Editor startup path.
    if(parser.isSet(functionSmoke)) {
        startup.info("qa.material_function", "mode=isolated_native_gpu");
        return run_material_function_smoke();
    }
    if(parser.isSet(viewportStressSmoke)) {
        auto const result=northstarcpp::editor::runViewportNavigationStress();
        auto const summary=std::string("actors=")+
            std::to_string(result.actor_count)+" components="+
            std::to_string(result.component_count)+" median_ms="+
            std::to_string(result.median_ms)+" grab_max_ms="+
            std::to_string(result.sample_max_ms)+
            " paint_p50_ms="+std::to_string(result.paint_p50_ms)+
            " paint_p95_ms="+std::to_string(result.paint_p95_ms)+
            " paint_p99_ms="+std::to_string(result.paint_p99_ms)+
            " paint_samples="+std::to_string(result.paint_samples);
        std::cout<<"Qt viewport navigation stress: PASS "<<summary<<std::endl;
        startup.info("qa.viewport_navigation",summary);
        return 0;
    }
    std::unique_ptr<QTemporaryDir> isolatedQaSettings;
    if(parser.isSet(qaCaptureEditor) || parser.isSet(captureProjectThumbnail) ||
       parser.isSet(contentDockSmoke) || parser.isSet(smoke) ||
       parser.isSet(gpuSmoke) || parser.isSet(mouseLookSmoke) ||
       parser.isSet(inspectorLayoutSmoke) ||
       parser.isSet(engineSharedSmoke) ||
       parser.isSet(placeActorsSmoke)) {
        // Never load stale QA layouts or touch a production Editor's settings.
        // Each test run starts with its own ephemeral QSettings profile.
        isolatedQaSettings=std::make_unique<QTemporaryDir>();
        if(!isolatedQaSettings->isValid())
            throw std::runtime_error("Cannot create isolated Qt QA settings");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,
                           isolatedQaSettings->path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,
                           isolatedQaSettings->path());
        if(parser.isSet(smoke) || parser.isSet(gpuSmoke) ||
           parser.isSet(inspectorLayoutSmoke)) {
            // Layout and authoring checks have separate GPU smoke tests.
            QSettings settings(QSettings::IniFormat,QSettings::UserScope,
                               "KaylasSystems","NorthStarQtEditor");
            using DrawMode=northstarcpp::editor::QtEditorViewport::DrawMode;
            settings.setValue("Viewport/DrawMode",int(DrawMode::Shaded));
            settings.setValue("Viewport/NativeAssetRenderingV2",true);
        }
    }
    // Project Manager launches this process with --project/--scene.
    // Make the loader visible BEFORE constructing the heavyweight Editor
    // (viewport, Content Browser, script host and graphics providers).
    // Non-project QA tools and a blank editor retain their previous startup.
    std::unique_ptr<northstarcpp::editor::QtSceneLoadingDialog> projectLoader;
    auto launchPhase=[&](int completed,QString const& phase,
                         QString const& description) {
        if(!projectLoader)return;
        auto const elapsed=projectLoader->advance(completed,phase,description);
        startup.info("project.loader",
            "stage="+std::to_string(completed)+
            " phase="+phase.toStdString()+
            " previous_duration_ms="+std::to_string(elapsed)+
            " elapsed_ms="+std::to_string(projectLoader->elapsedMs()));
    };
    if(parser.isSet(project) || parser.isSet(scene)) {
        auto const title=parser.isSet(project)?
            QFileInfo(parser.value(project)).fileName():
            QFileInfo(parser.value(scene)).completeBaseName();
        projectLoader=std::make_unique<northstarcpp::editor::QtSceneLoadingDialog>(
            title.isEmpty()?"NorthStar Project":title);
        // Four startup checkpoints, eight scene checkpoints, then first
        // display of the editor; no percentage is synthesized from a timer.
        projectLoader->configureStages(parser.isSet(scene)?13:5,4);
        if(!projectLoader->startIsolated()) {
            startup.warning("project.loader",
                "standalone host unavailable; using in-process Qt fallback");
            projectLoader->show();
        }else {
            startup.info("project.loader","mode=isolated_process");
        }
        launchPhase(0,"Launching NorthStar project",
                    "Preparing project services before the editor is created.");
    }
    launchPhase(1,"Initializing editor",
                "Constructing editor windows, viewport and document services.");
    auto window=startup.measure("qt.window", [&] {
        return std::make_unique<northstarcpp::editor::QtEditorWindow>();
    });
    launchPhase(2,"Editor initialized",
                "Resolving engine APIs, providers and asset catalog.");
    // Diagnostics are attached after construction, before async asset
    // indexing normally completes. Startup metadata is persisted as JSON.
    startup.info("qt.window.breakdown",window->startupBreakdown().toStdString());
    auto registry=window->engineApiRegistry();
    // Remove the raw-logger observer on every exit path, including early
    // smoke returns. A plugin may retain the registry after this window.
    struct RegistrySinkLifetime {
        std::shared_ptr<northstarcpp::api::EngineApiRegistry> registry;
        ~RegistrySinkLifetime() noexcept {
            try {if(registry)registry->set_event_sink({});}
            catch(...) {}
        }
    } registrySinkLifetime{registry};
    auto services=registry->describe(northstarcpp::api::ApiContext::editor);
    if(auto* browser=window->contentBrowser()) {
        startup.info("editor.assets.initial",
            "catalog_ready="+std::string(browser->catalogReady()?"true":"false")+
            " source="+std::string(browser->viewingSharedAssets()?
                                  "shared":"project")+
            " visible_records="+std::to_string(browser->recordCount()));
    }
    startup.info("editor.api.host",
        "scope=editor services="+std::to_string(services.size()));
    for(auto const& service:services) {
        startup.info("editor.api.service",
            "name="+service.name+" provider="+service.provider+
            " version="+std::to_string(service.major)+"."+
            std::to_string(service.minor));
    }
    if(logger) {
        if(auto* console=window->scriptConsole()) {
            console->setReportSink([logger](QString const& message) {
                auto const line=message.toStdString();
                logger->write(line.find("status=ERROR")!=std::string::npos?
                    northstarcpp::LogLevel::warn:
                    northstarcpp::LogLevel::info,
                    "engine.script.console",line);
            });
        }
        registry->set_event_sink([logger](auto const& e) {
            // Native providers are untrusted strings: sanitize and bound
            // metadata to prevent multiline log injection or log flooding.
            auto token=[](std::string_view value) {
                std::string out;out.reserve(std::min<std::size_t>(96,value.size()));
                for(unsigned char ch:value) {
                    if(out.size()>=96)break;
                    out.push_back((ch>='a'&&ch<='z') ||
                                  (ch>='A'&&ch<='Z') ||
                                  (ch>='0'&&ch<='9') ||
                                  ch=='_'||ch=='-'||ch=='.'?char(ch):'_');
                }
                return out;
            };
            std::string const message=
                "action="+token(e.action)+
                " service="+token(e.descriptor.name)+
                " provider="+token(e.descriptor.provider)+
                " active="+token(e.active_provider)+
                " version="+std::to_string(e.descriptor.major)+"."+
                              std::to_string(e.descriptor.minor)+
                " generation="+std::to_string(e.generation)+
                " stack_depth="+std::to_string(e.stack_depth);
            logger->write(e.action=="RESTORE"?
                northstarcpp::LogLevel::info:northstarcpp::LogLevel::debug,
                "engine.api.lifecycle",message);
        });
        QObject::connect(window->contentBrowser(),
            &northstarcpp::editor::QtContentBrowser::indexReport,
            window.get(),
            [logger](quint64 generation,int project,int shared,
                     qint64 elapsedMs,QString const& status) {
                // Counts only; never log source contents or absolute paths.
                auto const state=status.toStdString();
                std::string const summary=
                    "phase=index status="+state+
                    " generation="+std::to_string(generation)+
                    " project_records="+std::to_string(project)+
                    " shared_records="+std::to_string(shared)+
                    " elapsed_ms="+std::to_string(elapsedMs);
                logger->write(state=="FAIL"?northstarcpp::LogLevel::error:
                    state=="STALE"?northstarcpp::LogLevel::debug:
                        northstarcpp::LogLevel::info,
                    "engine.editor.assets",summary);
            });
    }
    launchPhase(3,"Resolving project configuration",
                "Validating project manifest, locating mounts and startup scene.");
    if(parser.isSet(project)) {
        auto const folder=QFileInfo(parser.value(project)).absoluteFilePath();
        QFileInfo const root(folder);
        QFileInfo const manifest(QDir(folder).filePath("northstarcpp.project.json"));
        if(!root.isDir() || root.isSymLink() || !manifest.isFile() ||
           manifest.isSymLink()) {
            startup.info("project.invalid","directory="+folder.toStdString());
            return 2;
        }
        auto const content=QDir(folder).filePath("assets");
        if(!QFileInfo(content).isDir() || QFileInfo(content).isSymLink()) {
            startup.info("project.invalid","assets="+content.toStdString());
            return 2;
        }
        window->contentBrowser()->setContentRoot(content);
        startup.info("project.selected","directory="+folder.toStdString());
        // A project can have no scene yet. Keep the editor's new blank
        // scene and bind all asset operations to the selected directory.
    }
    if(parser.isSet(scene)) {
        auto const file=parser.value(scene).toUtf8().toStdString();
        startup.info("scene.selected","path="+file);
        launchPhase(4,"Initializing startup scene",
                    "Loading scene data, components, asset mounts and renderer.");
        try {
            startup.measure("scene.load", [&] {
                if(!window->openScene(parser.value(scene),projectLoader.get()))
                    throw std::runtime_error("Qt Editor could not load selected scene");
            });
        } catch(std::exception const&) {
            return 2;
        }
    } else {
        launchPhase(4,"Project services ready",
                    "No startup scene selected; preparing editor workspace.");
    }
    startup.measure("qt.window_show", [&] {window->show();});
    launchPhase(parser.isSet(scene)?13:5,"Project opened",
                "Editor workspace ready; background asset streaming continues.");
    if(projectLoader) {
        projectLoader->close();
        projectLoader.reset();
    }
    if(parser.isSet(scriptConsoleSmoke)) {
        auto* console=window->findChild<northstarcpp::editor::QtEditorScriptConsole*>(
            "editorScriptConsole");
        auto* grant=window->findChild<QCheckBox*>("editorScriptAllowReads");
        if(!console || !grant || grant->isChecked()) {
            std::cerr<<"Editor Script Console: missing or unsafe default grant"<<std::endl;
            return 41;
        }
        auto run=[&](QString script)->bool {
            console->executeSource(std::move(script));
            QElapsedTimer watch;watch.start();
            while(console->busy() && watch.elapsed()<6500) {
                QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                QThread::msleep(5);
            }
            return !console->busy();
        };
        if(!run("1 + 2"))return 42;
        auto* results=console->results();
        auto* top=results?results->topLevelItem(0):nullptr;
        if(!top)return 43;
        if(top->text(1)=="ERROR") {
            std::cout<<"Editor Script Console: SKIP (ScriptRuntime unavailable): "
                     <<console->statusText().toStdString()<<std::endl;
            return 77;
        }
        if(!top->childCount() || top->child(0)->text(1)!="3")
            return 44;
        grant->setChecked(true);
        if(!run("engine.editor.reflection.components.listSchemas().length"))
            return 45;
        auto* granted=results->topLevelItem(results->topLevelItemCount()-1);
        if(!granted || granted->text(1)!="PASS" || !granted->childCount() ||
           granted->child(0)->text(2)!="number")
            return 46;
        grant->setChecked(false);
        if(!run("(function(){try{engine.editor.reflection.components."
                "listSchemas();return false}catch(e){return true}})()"))
            return 47;
        auto* revoked=results->topLevelItem(results->topLevelItemCount()-1);
        if(!revoked || revoked->text(1)!="PASS" ||
           !revoked->childCount() ||
           revoked->child(0)->text(1)!="true")
            return 48;
        if(!run("({asset:{kind:'mesh',lods:[1,2]},valid:true})"))
            return 49;
        auto* nested=results->topLevelItem(results->topLevelItemCount()-1);
        auto* object=nested && nested->childCount()?nested->child(0):nullptr;
        if(!nested || nested->text(1)!="PASS" || !object ||
           object->text(2)!="object" || object->childCount()<2)
            return 50;
        bool sawArray=false,sawBoolean=false;
        for(int i=0;i<object->childCount();++i) {
            auto* field=object->child(i);
            if(field->text(0)=="asset" && field->text(2)=="object") {
                for(int j=0;j<field->childCount();++j)
                    if(field->child(j)->text(0)=="lods" &&
                       field->child(j)->text(2)=="array" &&
                       field->child(j)->childCount()==2)sawArray=true;
            }
            if(field->text(0)=="valid" &&
               field->text(2)=="boolean" && field->text(1)=="true")
                sawBoolean=true;
        }
        if(!sawArray || !sawBoolean)return 51;
        // Real public-API authoring: one stable entity ID, explicit grant,
        // validated transaction, builtin Undo/Redo and default-deny.
        auto sceneApi=window->engineApiRegistry()->
            resolve<northstarcpp::editor::IEditorSceneApi>(
                "engine.editor.scene",northstarcpp::api::ApiContext::editor);
        auto* write=window->findChild<QCheckBox*>("editorScriptAllowSceneEdit");
        auto* allowed=window->findChild<QLineEdit*>("editorScriptAllowedEntityId");
        if(!sceneApi || !write || !allowed || write->isChecked())
            return 52;
        auto const objects=sceneApi->listObjects();
        if(objects.size()<2)return 53;
        auto const objectId=objects[0].id;
        auto const otherId=objects[1].id;
        auto const original=objects[0].name;
        QString const id=QString::number(objectId);
        auto const newName=QString("EditorApiRenameSmoke");
        grant->setChecked(true);
        if(!run(
            "(function(){const methods=engine.registry.listMethods();"
            "const cmd=methods.find(m=>m.capability==='engine.editor.commands'"
            " && m.method==='execute');"
            "return !!cmd && cmd.permission==='editor.entity.write'"
            " && cmd.granted===false && cmd.params.length===2"
            " && methods.some(m=>m.method==='getComponentFields'"
            " && m.returns==='EditorComponentFields')})()"))return 105;
        auto* inventory=results->topLevelItem(results->topLevelItemCount()-1);
        if(!inventory || !inventory->childCount() ||
           inventory->child(0)->text(1)!="true")return 106;
        if(!run("engine.editor.scene.listObjects()"))return 54;
        auto* listed=results->topLevelItem(results->topLevelItemCount()-1);
        if(!listed || listed->text(1)!="PASS" ||
           !listed->childCount() || listed->child(0)->text(2)!="array")
            return 55;
        // Exercise scene-query API through actual V8, not a mock handler.
        auto sceneQuery=window->engineApiRegistry()->
            resolve<northstarcpp::editor::IEditorSceneQueryApi>(
                "engine.editor.scene.query",northstarcpp::api::ApiContext::editor);
        if(!sceneQuery || sceneQuery->summary().object_count!=objects.size())
            return 68;
        if(!run(QString(
            "(function(){const s=engine.editor.scene.getSummary();"
            "return s.objectCount===%1 && typeof s.name==='string'"
            " && s.version>=2 && typeof s.dirty==='boolean'})()")
            .arg(objects.size())))return 69;
        auto* summaryResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!summaryResult || summaryResult->text(1)!="PASS" ||
           !summaryResult->childCount() ||
           summaryResult->child(0)->text(1)!="true")return 70;
        if(!run(QString(
            "(function(){const o=engine.editor.scene.getObject('%1');"
            "return !!o && o.id==='%1' && o.name.length>0"
            " && Array.isArray(o.position) && o.position.length===3"
            " && Array.isArray(o.rotation) && Array.isArray(o.scale)"
            " && typeof o.collision==='boolean'})()").arg(id)))return 71;
        auto* objectResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!objectResult || objectResult->text(1)!="PASS" ||
           !objectResult->childCount() ||
           objectResult->child(0)->text(1)!="true")return 72;
        if(!run(QString(
            "(function(){const r=engine.editor.commands.getRevision();"
            "const p=engine.editor.scene.listObjectsPage(0,r);"
            "const empty=engine.editor.scene.listObjectsPage(4294967295,r);"
            "const unknown=engine.editor.scene.getComponentFields('%1',"
            "'com.northstar.missing',r);"
            "return p.revision===r && p.total===%2"
            " && p.objects.length<=128 && p.objects.some(o=>o.id==='%1')"
            " && empty.objects.length===0 && unknown===null})()")
            .arg(id).arg(objects.size())))return 101;
        auto* pageResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!pageResult || pageResult->text(1)!="PASS" ||
           !pageResult->childCount() ||
           pageResult->child(0)->text(1)!="true")return 102;
        if(!run(
            "(function(){const r=engine.editor.commands.getRevision();"
            "try{engine.editor.scene.listObjectsPage(0,String(Number(r)+1));"
            "return false}catch(e){return true}})()"))return 103;
        auto* staleResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!staleResult || !staleResult->childCount() ||
           staleResult->child(0)->text(1)!="true")return 104;
        if(!run(QString(
            "(function(){const v=engine.editor.vehicles.describe('%1');"
            "return v.id==='%1' && typeof v.massKg==='number' && "
            "typeof v.collision==='boolean' && Array.isArray(v.componentTypes)"
            " && !('payload' in v)})()").arg(id)))return 99;
        auto* vehicleResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!vehicleResult || vehicleResult->text(1)!="PASS" ||
           !vehicleResult->childCount() ||
           vehicleResult->child(0)->text(1)!="true")return 100;
        if(!run(QString(
            "(function(){const c=engine.editor.scene.listComponents('%1');"
            "return Array.isArray(c) && c.every(x=>x.entityId==='%1'"
            " && typeof x.type==='string' && typeof x.payloadBytes==='number'"
            " && !('payload' in x))})()").arg(id)))return 73;
        auto* componentResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!componentResult || componentResult->text(1)!="PASS" ||
           !componentResult->childCount() ||
           componentResult->child(0)->text(1)!="true")return 74;
        if(!run(
            "engine.editor.scene.getObject('18446744073709551615')===null"))
            return 75;
        auto* absentResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!absentResult || !absentResult->childCount() ||
           absentResult->child(0)->text(1)!="true")return 76;
        auto const renameScript=QString(
            "engine.editor.scene.renameObject('%1','%2')")
            .arg(id,newName);
        // Read permission alone never grants the write method.
        if(!run(QString(
            "(function(){try{%1;return false}catch(e){return true}})()")
            .arg(renameScript)))return 56;
        auto* denied=results->topLevelItem(results->topLevelItemCount()-1);
        if(!denied || denied->text(1)!="PASS" ||
           denied->child(0)->text(1)!="true" ||
           sceneApi->listObjects()[0].name!=original)
            return 57;
        allowed->setText(id);
        write->setChecked(true);
        if(!run(
            "(function(){const m=engine.registry.listMethods();"
            "return m.some(x=>x.capability==='engine.editor.commands'"
            " && x.method==='execute' && x.granted===true)})()"))
            return 107;
        auto* enabledInventory=results->topLevelItem(
            results->topLevelItemCount()-1);
        if(!enabledInventory || !enabledInventory->childCount() ||
           enabledInventory->child(0)->text(1)!="true")return 108;
        if(!run(renameScript))return 58;
        auto* receipt=results->topLevelItem(results->topLevelItemCount()-1);
        if(!receipt || receipt->text(1)!="PASS" ||
           sceneApi->listObjects()[0].name!=newName.toStdString())
            return 59;
        // Even with an active write grant, a different stable ID is denied.
        if(!run(QString(
            "(function(){try{engine.editor.scene.renameObject('%1',"
            "'ForbiddenChange');return false}catch(e){return true}})()")
            .arg(otherId)))return 60;
        auto* blocked=results->topLevelItem(results->topLevelItemCount()-1);
        if(!blocked || blocked->text(1)!="PASS" ||
           blocked->child(0)->text(1)!="true" ||
           sceneApi->listObjects()[1].name!=objects[1].name)
            return 61;
        QAction* undoAction=nullptr;
        QAction* redoAction=nullptr;
        for(auto* action:window->findChildren<QAction*>()) {
            if(action->text()=="&Undo")undoAction=action;
            if(action->text()=="&Redo")redoAction=action;
        }
        if(!undoAction || !redoAction || !undoAction->isEnabled())
            return 62;
        undoAction->trigger();
        if(sceneApi->listObjects()[0].name!=original)return 63;
        if(!redoAction->isEnabled())return 64;
        redoAction->trigger();
        if(sceneApi->listObjects()[0].name!=newName.toStdString())
            return 65;
        undoAction->trigger(); // no source document changes left after smoke
        write->setChecked(false);
        if(!run(QString(
            "(function(){try{%1;return false}catch(e){return true}})()")
            .arg(renameScript)))return 66;
        auto* revokedWrite=results->topLevelItem(results->topLevelItemCount()-1);
        if(!revokedWrite || revokedWrite->child(0)->text(1)!="true" ||
           sceneApi->listObjects()[0].name!=original)
            return 67;
        if(!run(QString(
            "(function(){return typeof engine.editor.materials.getAssigned('%1')"
            "==='string'})()").arg(id)))return 93;
        auto* assignedResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!assignedResult || !assignedResult->childCount() ||
           assignedResult->child(0)->text(1)!="true")return 94;
        if(!run(
            "(function(){let p=engine.editor.runtime.listProviders();"
            "return Array.isArray(p) && p.length>0"
            " && p.some(x=>x.capability.includes('physics'))"
            " && p.every(x=>typeof x.available==='boolean'"
            " && !('source' in x) && !('error' in x))})()"))
            return 95;
        auto* providerResult=results->topLevelItem(results->topLevelItemCount()-1);
        if(!providerResult || !providerResult->childCount() ||
           providerResult->child(0)->text(1)!="true")return 96;
        auto commands=window->engineApiRegistry()->
            resolve<northstarcpp::editor::IEditorCommandsApi>(
                "engine.editor.commands",northstarcpp::api::ApiContext::editor);
        if(!commands)return 80;
        auto const previous=sceneQuery->getObject(objectId)->position;
        if(!run("typeof engine.editor.commands.getRevision()==='string'"))
            return 81;
        if(!run(QString(
            "(function(){try{engine.editor.commands.execute("
            "[{type:'rename',id:'%1',name:'Denied'}],"
            "engine.editor.commands.getRevision());return false}"
            "catch(e){return true}})()").arg(id)))return 82;
        auto* deniedCommands=results->topLevelItem(results->topLevelItemCount()-1);
        if(!deniedCommands || !deniedCommands->childCount() ||
           deniedCommands->child(0)->text(1)!="true")return 83;
        write->setChecked(true);
        auto const priorRevision=commands->revision();
        auto const batch=QString(
            "engine.editor.commands.execute(["
            "{type:'rename',id:'%1',name:'BatchAuthoringSmoke'},"
            "{type:'position',id:'%1',value:[%2,%3,%4]}],"
            "engine.editor.commands.getRevision())")
            .arg(id).arg(double(previous[0])+1.,0,'g',9)
            .arg(double(previous[1]),0,'g',9)
            .arg(double(previous[2]),0,'g',9);
        if(!run(batch))return 84;
        if(sceneApi->listObjects()[0].name!="BatchAuthoringSmoke" ||
           commands->revision()!=priorRevision+1 ||
           sceneQuery->getObject(objectId)->position[0]!=previous[0]+1.f)
            return 85;
        bool rejected=false;
        try {
            northstarcpp::editor::EditorCommand stale;
            stale.entity_id=objectId;
            stale.kind=northstarcpp::editor::EditorCommandKind::rename;
            stale.text="Stale";
            commands->execute({{stale},priorRevision});
        }catch(std::runtime_error const&){rejected=true;}
        if(!rejected || commands->revision()!=priorRevision+1)return 86;
        // Atomicity: an invalid second operation must roll back a valid
        // first operation without changing scene, revision or Undo stack.
        northstarcpp::editor::EditorCommand first;
        first.entity_id=objectId;
        first.kind=northstarcpp::editor::EditorCommandKind::rename;
        first.text="ShouldRollback";
        northstarcpp::editor::EditorCommand invalid;
        invalid.entity_id=otherId;
        invalid.kind=northstarcpp::editor::EditorCommandKind::set_scale;
        invalid.value={-1.f,1.f,1.f};
        bool aborted=false;
        try {commands->execute({{first,invalid},commands->revision()});}
        catch(std::invalid_argument const&){aborted=true;}
        if(!aborted || sceneApi->listObjects()[0].name!="BatchAuthoringSmoke" ||
           commands->revision()!=priorRevision+1)return 97;
        // No-op batch must not create a hidden Undo checkpoint.
        first.text="BatchAuthoringSmoke";
        auto const noOp=commands->execute({{first},commands->revision()});
        if(noOp.changed || commands->revision()!=priorRevision+1)return 98;
        if(!run(QString(
            "(function(){try{engine.editor.commands.execute(["
            "{type:'rename',id:'%1',name:'Intrusion'}],"
            "engine.editor.commands.getRevision());return false}"
            "catch(e){return true}})()").arg(otherId)))return 87;
        auto* otherDenied=results->topLevelItem(results->topLevelItemCount()-1);
        if(!otherDenied || !otherDenied->childCount() ||
           otherDenied->child(0)->text(1)!="true")return 88;
        undoAction->trigger();
        if(sceneApi->listObjects()[0].name!=original ||
           sceneQuery->getObject(objectId)->position!=previous)return 89;
        redoAction->trigger();
        if(sceneApi->listObjects()[0].name!="BatchAuthoringSmoke")return 90;
        undoAction->trigger();
        write->setChecked(false);

        // Real VFS extension host smoke: explicit opt-in, permission denial,
        // independent persistent V8 realms, transactional hot reload and
        // rollback to the last healthy generation on invalid JavaScript.
        QTemporaryDir extensionFixture;
        if(!extensionFixture.isValid())return 109;
        auto const base=extensionFixture.path();
        auto const extensionFolder=base+"/assets/scripts/extensions/qa_mod";
        if(!QDir().mkpath(extensionFolder))return 110;
        auto writeAsset=[](QString const& path,QByteArray const& data) {
            QFile file(path);
            if(!file.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
            return file.write(data)==data.size();
        };
        auto const manifestPath=base+"/assets/scripts/extensions/index.json";
        auto const scriptPath=extensionFolder+"/main.js";
        auto const manifest=QByteArray(
            R"({"schema":"northstar.editor.extensions.v1","extensions":[)"
            R"({"id":"qa_mod","version":"1.0","entry":"scripts/extensions/qa_mod/main.js",)"
            R"("permissions":["editor.read"]}]})");
        auto const scriptV1=QByteArray(
            "engine.on('northstar.editor.scene.changed',function(event) {"
            " if(!event || !event.revision) throw new Error('missing revision');"
            " });"
            "if(!engine.registry.listMethods().some(m=>m.method==='getSummary'))"
            " throw new Error('no Editor API grant');");
        if(!writeAsset(manifestPath,manifest) ||
           !writeAsset(scriptPath,scriptV1))return 111;
        auto pumpExtensions=[&]() {
            QElapsedTimer timer;timer.start();
            while(console->extensionBusy() && timer.elapsed()<9500) {
                QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                QThread::msleep(5);
            }
            QCoreApplication::processEvents();
            return !console->extensionBusy();
        };
        console->setProjectRoot(base);
        grant->setChecked(false);
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("rejected"))
            return 112;
        grant->setChecked(true);
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("1 loaded") ||
           !console->extensionStatusText().contains("0 rejected"))
            return 113;
        console->emitExtensionEvent(
            "northstar.editor.scene.changed","{\"revision\":\"5\"}");
        auto const scriptV2=scriptV1+QByteArray("\nvoid 0;");
        if(!writeAsset(scriptPath,scriptV2))return 114;
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("1 updated"))
            return 115;
        if(!writeAsset(scriptPath,"const = ;"))return 116;
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("1 loaded") ||
           !console->extensionStatusText().contains("1 rejected"))
            return 117;
        if(!writeAsset(scriptPath,scriptV1))return 118;
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("1 updated"))
            return 119;
        // An extension cannot elevate its privileges by editing its own
        // manifest. Even an editor scene grant is insufficient without the
        // separate user opt-in to extension authoring.
        auto* allowExtensionWrites=console->findChild<QCheckBox*>(
            "editorExtensionAllowWrites");
        if(!allowExtensionWrites || allowExtensionWrites->isChecked())
            return 121;
        auto const authoringManifest=QByteArray(
            R"({"schema":"northstar.editor.extensions.v1","extensions":[)"
            R"({"id":"qa_mod","version":"1.0","entry":"scripts/extensions/qa_mod/main.js",)"
            R"("permissions":["editor.read","editor.entity.write"]}]})");
        auto const modName=QString("ScopedEditorExtensionSmoke");
        auto const authoringSource=QString(
            "const revision=engine.editor.commands.getRevision();"
            "const receipt=engine.editor.commands.execute(["
            "{type:'rename',id:'%1',name:'%2'}],revision);"
            "if(!receipt.changed)throw new Error('Mod did not author');"
            ).arg(id,modName).toUtf8();
        if(!writeAsset(manifestPath,authoringManifest) ||
           !writeAsset(scriptPath,authoringSource))return 122;
        write->setChecked(true);
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("rejected") ||
           sceneApi->listObjects()[0].name!=original)
            return 123;
        allowExtensionWrites->setChecked(true);
        auto* approvedMod=console->findChild<QLineEdit*>(
            "editorExtensionAuthorizedId");
        if(!approvedMod)return 126;
        approvedMod->setText("different_mod");
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("rejected") ||
           sceneApi->listObjects()[0].name!=original)
            return 127;
        approvedMod->setText("qa_mod");
        console->loadProjectExtensions();
        if(!pumpExtensions() ||
           !console->extensionStatusText().contains("1 loaded") ||
           !console->extensionStatusText().contains("0 rejected") ||
           sceneApi->listObjects()[0].name!=modName.toStdString())
            return 124;
        undoAction->trigger();
        if(sceneApi->listObjects()[0].name!=original)return 125;
        allowExtensionWrites->setChecked(false);
        write->setChecked(false);
        grant->setChecked(false);
        if(!console->extensionStatusText().contains("unloaded"))
            return 120;
        // Queued filesystem notifications must not silently restart mods
        // after explicit permission revocation.
        if(!writeAsset(scriptPath,scriptV2))return 128;
        {
            QElapsedTimer debounce;debounce.start();
            while(debounce.elapsed()<600) {
                QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                QThread::msleep(5);
            }
        }
        if(console->extensionBusy() ||
           !console->extensionStatusText().contains("unloaded"))
            return 129;
        console->setProjectRoot({});
        std::cout<<"Editor Script Console: PASS (V8, ACL, commands, "
                    "ExtensionHost VFS, grants, events and hot reload)"<<std::endl;
        return 0;
    }
    if(parser.isSet(engineSharedSmoke)) {
        bool passed=false;
        QString detail;
        try {
            using northstarcpp::editor::window_detail::native;
            using northstarcpp::editor::window_detail::qpath;
            QTemporaryDir fixture;
            if(!fixture.isValid())
                throw std::runtime_error("Cannot create content mount fixture");
            auto const tree=fixture.path()+"/repo";
            auto const expected=tree+
                "/engine/northstarcpp/resources/sharedAssets";
            if(!QDir().mkpath(expected+"/models") ||
               !QDir().mkpath(tree+"/out/build/Release"))
                throw std::runtime_error("Failed to create source-tree fixture");
            auto found=northstarcpp::asset_paths::locate_shared_root(native(tree+"/out/build/Release"));
            if(QDir::cleanPath(qpath(found))!=
               QDir::cleanPath(QFileInfo(expected).canonicalFilePath()))
                throw std::runtime_error("Engine source-tree shared mount was not located");
            auto const actual=northstarcpp::asset_paths::locate_shared_root(native(
                QCoreApplication::applicationDirPath()));
            if(actual.empty() || !QFileInfo(qpath(actual)).isDir())
                throw std::runtime_error("Installed editor shared asset root is missing");
            auto* browser=window->contentBrowser();
            if(!browser)
                throw std::runtime_error("Editor Content Browser not available");
            if(QDir::cleanPath(browser->sharedContentRoot())!=
               QDir::cleanPath(qpath(actual)))
                throw std::runtime_error("Content Browser was not given the engine mount");
            browser->selectAssetSource(true);
            QElapsedTimer elapsed;elapsed.start();
            while(elapsed.elapsed()<15000 && browser->recordCount()<10) {
                QCoreApplication::processEvents(QEventLoop::AllEvents,30);
                QThread::msleep(10);
            }
            auto* treeWidget=browser->findChild<QTreeWidget*>("folderTree");
            if(browser->recordCount()<10 || !treeWidget ||
               treeWidget->topLevelItemCount()<2 ||
               treeWidget->topLevelItem(1)->text(0)!="Engine Shared Assets")
                throw std::runtime_error("Engine mount did not index and display");
            // Prove that actual shared assets (not just a persistent root
            // label) are selectable via their canonical VFS references.
            auto const sample=qpath(actual/"models/weapon/pistol/pistol.ydd");
            if(QFileInfo(sample).isFile()) {
                browser->revealAsset("models/weapon/pistol/pistol.ydd");
                QElapsedTimer selection;selection.start();
                while(selection.elapsed()<3500 &&
                      browser->currentSelection()!="models/weapon/pistol/pistol.ydd" &&
                      browser->currentFolder()!="models/weapon/pistol/pistol.ydd") {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,25);
                    QThread::msleep(8);
                }
                if(browser->currentSelection()!="models/weapon/pistol/pistol.ydd" &&
                   browser->currentFolder()!="models/weapon/pistol/pistol.ydd")
                    throw std::runtime_error("Cannot reveal pistol: path="+browser->currentSelection().toStdString()+" reference="+browser->selectedAsset().toStdString());
            }
            detail=QString("path=%1 indexed=%2")
                .arg(qpath(actual)).arg(browser->recordCount());
            passed=true;
        }catch(std::exception const& e) {
            detail=QString::fromUtf8(e.what());
        }
        std::cout<<"Qt Engine Shared Assets: "<<(passed?"PASS":"FAIL")
                 <<" "<<detail.toStdString()<<std::endl;
        return passed?0:29;
    }
    if(parser.isSet(captureProjectThumbnail)) {
        // On-demand capture of real GPU viewport pixels. Never synthetic art.
        auto* timer=new QTimer(window.get());
        timer->setInterval(450);
        auto tries=std::make_shared<int>(0);
        QObject::connect(timer,&QTimer::timeout,window.get(),
                [&app,&window,timer,tries] {
            ++*tries;
            QString diagnostic;
            if(window->captureProjectThumbnail(&diagnostic)) {
                timer->stop();
                std::cout<<"NorthStar project scene thumbnail saved: "
                         <<diagnostic.toStdString()<<std::endl;
                app->exit(0);
            } else if(*tries>=20) {
                timer->stop();
                std::cerr<<"Scene thumbnail capture failed: "
                         <<diagnostic.toStdString()<<std::endl;
                app->exit(19);
            }
        });
        timer->start();
        return app->exec();
    }
    auto selectFirstActor=[&window] {
        auto* tree=window->findChild<QTreeWidget*>("actorTree");
        if(!tree)return false;
        for(QTreeWidgetItemIterator it(tree);*it;++it) {
            if((*it)->data(0,Qt::UserRole).toInt()<0)continue;
            tree->setCurrentItem(*it);
            return true;
        }
        return false;
    };
    if(parser.isSet(qaCaptureEditor)) {
        if(auto* layout=window->findChild<QAction*>("defaultEditorLayoutAction"))
            layout->trigger();
        window->showContentBrowser();
        // The built-in demo can have no project files; show real engine assets for layout QA.
        window->contentBrowser()->selectAssetSource(true);
        if(selectFirstActor()) {
            if(auto* focus=window->findChild<QAction*>("viewportFocusAction"))
                focus->trigger();
            if(auto* transform=window->findChild<QAction*>("detailsJumpToTransform"))
                transform->trigger();
        }
        QString const path=parser.value(qaCaptureEditor);

        // Wait for the async Content Browser catalog, not just a fixed
        // start-up delay. Keep the QA capture bounded at approximately 12 s.
        auto* timer=new QTimer(window.get());
        timer->setInterval(350);
        auto probes=std::make_shared<int>(0);
        QObject::connect(timer,&QTimer::timeout,window.get(),
                [&app,&window,timer,probes,path] {
            if(window->contentBrowser()->recordCount()==0 && ++*probes<35)
                return;
            timer->stop();
            QCoreApplication::processEvents();
            QPixmap capture;
            if(QGuiApplication::platformName()=="windows" && window->screen()) {
                // QWidget::grab omits the native GPU child. Desktop capture
                // requires actual OS foreground ownership, not just Qt activation.
                window->raise();
                window->activateWindow();
                QCoreApplication::processEvents();
#ifdef _WIN32
                auto const editorHwnd=reinterpret_cast<HWND>(window->winId());
                auto ownsForeground=[&] {
                    return window->isActiveWindow() &&
                        GetForegroundWindow()==editorHwnd;
                };
                if(ownsForeground()) {
                    auto const origin=window->mapToGlobal(QPoint(0,0));
                    capture=window->screen()->grabWindow(0,origin.x(),origin.y(),
                        window->width(),window->height());
                    // A focus change during the grab invalidates its pixels.
                    if(!ownsForeground()) {
                        capture=QPixmap();
                        qWarning()<<"QA capture refused: Windows foreground changed during capture";
                    }
                } else {
                    qWarning()<<"QA capture refused: editor is not the Windows foreground window";
                }
#else
                qWarning()<<"QA capture refused: Windows foreground verification is unavailable";
#endif
            } else capture=window->grab();
            bool const success=!capture.isNull() && capture.save(path,"PNG");
            std::cout<<(success?"Qt Windows editor screenshot saved: ":
                        "Qt Windows editor screenshot failed: ")
                     <<path.toStdString()<<std::endl;
            app->exit(success?0:19);
        });
        timer->start();
        return app->exec();
    }
    if(parser.isSet(focusContentBrowser))
        window->showContentBrowser();
    if(parser.isSet(mouseLookSmoke)) {
        bool passed=false;
        try {
            auto* viewport=window->findChild<
                northstarcpp::editor::QtEditorViewport*>("sceneViewport");
            if(!viewport)throw std::runtime_error("Qt Scene Viewport not found");
            QCoreApplication::processEvents();
            auto mouseGesture=[&](Qt::MouseButton button,QPointF from,QPointF to) {
                QMouseEvent press(QEvent::MouseButtonPress,from,
                    QPointF(viewport->mapToGlobal(from.toPoint())),
                    button,button,Qt::NoModifier);
                QCoreApplication::sendEvent(viewport,&press);
                QMouseEvent move(QEvent::MouseMove,to,
                    QPointF(viewport->mapToGlobal(to.toPoint())),
                    Qt::NoButton,button,Qt::NoModifier);
                QCoreApplication::sendEvent(viewport,&move);
                QMouseEvent release(QEvent::MouseButtonRelease,to,
                    QPointF(viewport->mapToGlobal(to.toPoint())),
                    button,Qt::NoButton,Qt::NoModifier);
                QCoreApplication::sendEvent(viewport,&release);
            };
            auto pose=viewport->camera().pose;
            pose.position={0.f,1.f,-10.f};
            pose.yaw=pose.pitch=0.f;
            viewport->setOrbitMode(false,{0,1,0},4.f);
            viewport->setCameraPose(pose);
            mouseGesture(Qt::RightButton,{260,180},{305,138});
            if(viewport->camera().pose.yaw<=.001f ||
               viewport->camera().pose.pitch<=.001f)
                throw std::runtime_error(
                    "RMB fly drag right/up uses inverted look direction");
            // Hover without a held mouse button must not rotate the view.
            auto const afterDrag=viewport->camera().pose;
            QMouseEvent hover(QEvent::MouseMove,{275,210},
                QPointF(viewport->mapToGlobal(QPoint(275,210))),
                Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(viewport,&hover);
            if(std::abs(viewport->camera().pose.yaw-afterDrag.yaw)>1.e-6f ||
               std::abs(viewport->camera().pose.pitch-afterDrag.pitch)>1.e-6f)
                throw std::runtime_error("Camera rotates on passive hover");
            viewport->setOrbitMode(true,{0.f,1.f,0.f},4.f);
            viewport->setOrbitAngles(0.f,0.f);
            mouseGesture(Qt::LeftButton,{260,180},{305,138});
            auto const& orbit=viewport->camera();
            if(orbit.pose.yaw<=.001f || orbit.pose.pitch<=.001f)
                throw std::runtime_error(
                    "LMB orbit drag right/up uses inverted look direction");
            auto const f=orbit.forward();
            auto const d=viewport->orbitDistance();
            auto const pivot=northstarcpp::Vector3{
                orbit.pose.position.x+f.x*d,
                orbit.pose.position.y+f.y*d,
                orbit.pose.position.z+f.z*d};
            if(std::abs(pivot.x)>1.e-3f ||
               std::abs(pivot.y-1.f)>1.e-3f ||
               std::abs(pivot.z)>1.e-3f)
                throw std::runtime_error("Orbit target moved during mouse look");
            viewport->setOrbitMode(false,{0.f,1.f,0.f},4.f);
            // Unreal-style flight: RMB must be held; plain W/A/S/D/Q/E
            // must work without Ctrl. A standalone key press must not fly.
            auto keyboard=[&](int key,bool down,Qt::KeyboardModifiers modifiers=
                    Qt::NoModifier) {
                QKeyEvent evt(down?QEvent::KeyPress:QEvent::KeyRelease,
                              key,modifiers);
                QCoreApplication::sendEvent(viewport,&evt);
                return evt.isAccepted();
            };
            auto mouseButton=[&](bool down) {
                QMouseEvent evt(down?QEvent::MouseButtonPress:
                    QEvent::MouseButtonRelease,{260,180},
                    QPointF(viewport->mapToGlobal(QPoint(260,180))),
                    Qt::RightButton,
                    down?Qt::RightButton:Qt::NoButton,Qt::NoModifier);
                QCoreApplication::sendEvent(viewport,&evt);
            };
            viewport->setFocus(Qt::OtherFocusReason);
            viewport->setCameraPose(pose);
            keyboard(Qt::Key_W,true);
            viewport->advanceFly(.1f);
            keyboard(Qt::Key_W,false);
            if(viewport->camera().pose.position.z!=pose.position.z)
                throw std::runtime_error("W moves the camera without RMB");
            mouseButton(true);
            // Qt's ShortcutOverride must capture W before menu actions,
            // independent of Ctrl modifier.
            QKeyEvent shortcut(QEvent::ShortcutOverride,Qt::Key_W,Qt::NoModifier);
            shortcut.ignore();
            QCoreApplication::sendEvent(viewport,&shortcut);
            if(!shortcut.isAccepted())
                throw std::runtime_error("RMB+W not protected from menu shortcut");
            mouseButton(false);
            shortcut.ignore();
            QCoreApplication::sendEvent(viewport,&shortcut);
            if(shortcut.isAccepted())
                throw std::runtime_error("W shortcut captured outside flight");
            auto checkMovement=[&](int key,northstarcpp::Vector3 expected) {
                viewport->setCameraPose(pose);
                mouseButton(true);
                if(!keyboard(key,true))
                    throw std::runtime_error("RMB navigation key was rejected");
                viewport->advanceFly(.1f);
                keyboard(key,false);
                mouseButton(false);
                auto const now=viewport->camera().pose.position;
                auto const delta=northstarcpp::Vector3{now.x-pose.position.x,
                    now.y-pose.position.y,now.z-pose.position.z};
                auto const along=delta.x*expected.x+
                    delta.y*expected.y+delta.z*expected.z;
                if(along<=.005f)
                    throw std::runtime_error(
                        "RMB+key="+std::to_string(key)+
                        " wrong direction: dx="+std::to_string(delta.x)+
                        " dy="+std::to_string(delta.y)+
                        " dz="+std::to_string(delta.z));
                // Releasing RMB must also cancel held flight/inertia.
                viewport->advanceFly(.1f);
                auto const after=viewport->camera().pose.position;
                if(after.x!=now.x || after.y!=now.y || after.z!=now.z)
                    throw std::runtime_error("Flight continues after RMB release");
            };
            checkMovement(Qt::Key_W,{0.f,0.f,1.f});
            checkMovement(Qt::Key_S,{0.f,0.f,-1.f});
            checkMovement(Qt::Key_A,{-1.f,0.f,0.f});
            checkMovement(Qt::Key_D,{1.f,0.f,0.f});
            checkMovement(Qt::Key_Q,{0.f,-1.f,0.f});
            checkMovement(Qt::Key_E,{0.f,1.f,0.f});
#ifdef _WIN32
            // Windows physical scan code for the W key. Supports Cyrillic
            // keyboard layouts even when Qt's symbolic key is not Latin W.
            viewport->setCameraPose(pose);
            mouseButton(true);
            QKeyEvent nativeW(QEvent::KeyPress,Qt::Key_unknown,
                Qt::NoModifier,0x11,0,0);
            QCoreApplication::sendEvent(viewport,&nativeW);
            viewport->advanceFly(.1f);
            QKeyEvent nativeWRelease(QEvent::KeyRelease,Qt::Key_unknown,
                Qt::NoModifier,0x11,0,0);
            QCoreApplication::sendEvent(viewport,&nativeWRelease);
            mouseButton(false);
            if(viewport->camera().pose.position.z<=pose.position.z+.005f)
                throw std::runtime_error(
                    "Physical W scan code ignored in non-Latin keyboard layout");
#endif
            passed=true;
        }catch(std::exception const& error) {
            std::cerr<<"Qt camera mouse-look smoke failed: "<<error.what()
                     <<std::endl;
        }
        std::cout<<"Qt RMB fly + LMB orbit mouse-look direction: "
                 <<(passed?"PASS":"FAIL")<<std::endl;
        return passed?0:17;
    }
    if(parser.isSet(embeddedRenderSmoke)) {
        QTemporaryDir temporary;
        bool success=false;
        if(temporary.isValid()) {
            auto const content=temporary.path()+"/assets";
            if(QDir().mkpath(content)) {
                auto const name=temporary.path()+"/embedded-scene.nscn";
                try {
                    northstarcpp::save_scene(northstarcpp::make_startup_scene(),
                        std::filesystem::u8path(name.toUtf8().toStdString()));
                    auto const player=window->playerExecutable();
                    success=!player.isEmpty() &&
                        window->runEmbeddedRenderSmoke(player,name);
                }catch(std::exception const& e) {
                    std::cerr<<"Player scene fixture: "<<e.what()<<std::endl;
                }
            }
        }
        std::cout<<"Qt Play In Editor real WARP renderer/Escape: "
                 <<(success?"PASS":"FAIL")<<std::endl;
        return success?0:17;
    }
    if(parser.isSet(embeddedGameSmoke)) {
        auto const player=window->playerExecutable();
        bool const success=!player.isEmpty() &&
            window->runEmbeddedPlaySmoke(player);
        std::cout<<"Qt Play In Editor fullscreen/IPC/Escape: "
                 <<(success?"PASS":"FAIL")<<std::endl;
        return success?0:16;
    }
    if(parser.isSet(inspectorLayoutSmoke)) {
        bool passed=false;
        QString error;
        auto* inspector=window->findChild<QDockWidget*>("inspectorDock");
        auto* content=window->findChild<QDockWidget*>("contentDock");
        auto* panel=window->findChild<QWidget*>("inspectorPanel");
        auto* search=window->findChild<QLineEdit*>("detailsPropertySearch");
        auto* scroll=window->findChild<QScrollArea*>("inspectorScrollArea");
        auto* form=window->findChild<QWidget*>("inspectorFormContent");
        auto* apply=window->findChild<QPushButton*>("applyObjectProperties");
        auto* components=window->findChild<QTreeWidget*>("sceneComponentsTree");
        auto* componentsSection=window->findChild<QToolButton*>("detailsCategoryComponents");
        auto* toolbar=window->findChild<QWidget*>("detailsToolbar");
        auto* footer=window->findChild<QWidget*>("detailsFooter");
        auto* empty=window->findChild<QLabel*>("detailsEmptySelection");
        auto* jump=window->findChild<QAction*>("detailsJumpToComponents");
        try {
            if(!inspector || !content || !panel || !search || !scroll ||
               !form || !apply || !components || !componentsSection ||
               !toolbar || !footer || !empty || !jump || search->parentWidget()!=toolbar ||
               apply->parentWidget()!=footer || footer->parentWidget()!=panel ||
               inspector->widget()!=panel || scroll->parentWidget()!=panel ||
               scroll->widget()!=form || !search->isClearButtonEnabled())
                throw std::runtime_error("Inspector scroll widget hierarchy incomplete");
            if(empty->isHidden() || search->isEnabled() || !footer->isHidden())
                throw std::runtime_error("Details empty selection is not shown");
            if(!selectFirstActor() || !empty->isHidden() ||
               !search->isEnabled() || footer->isHidden())
                throw std::runtime_error("Selecting an actor did not reveal Details");
            // Filtering must preserve the search bar and restore hidden rows.
            auto* propertyForm=qobject_cast<QFormLayout*>(form->layout());
            auto* collisionGroup=window->findChild<QGroupBox*>("collisionShapeGroup");
            if(!propertyForm || !collisionGroup)
                throw std::runtime_error("Inspector filter has no property form");
            {
                QSignalBlocker keepUserPreference(componentsSection);
                componentsSection->setChecked(true);
            }
            search->setText("collision");
#if QT_VERSION >= QT_VERSION_CHECK(6,4,0)
            if(!propertyForm->isRowVisible(collisionGroup) || apply->isHidden())
                throw std::runtime_error("Details property filter returned wrong rows");
#endif
            search->clear();
#if QT_VERSION >= QT_VERSION_CHECK(6,4,0)
            if(!propertyForm->isRowVisible(componentsSection))
                throw std::runtime_error("Clearing Details search did not restore rows");
#endif
            if(inspector->features().testFlag(QDockWidget::DockWidgetFloatable))
                throw std::runtime_error("Inspector can float above another panel");
            if(scroll->minimumHeight()>80)
                throw std::runtime_error("Inspector form still enforces a large scroll height");
            auto* levelLayout=window->findChild<QAction*>("defaultEditorLayoutAction");
            auto* outliner=window->findChild<QDockWidget*>("worldOutlinerDock");
            if(!levelLayout || !outliner)
                throw std::runtime_error("Missing default Level Editing layout");
            levelLayout->trigger();
            QCoreApplication::processEvents();
            if(window->dockWidgetArea(outliner)!=Qt::RightDockWidgetArea ||
               window->dockWidgetArea(inspector)!=Qt::RightDockWidgetArea ||
               outliner->geometry().bottom()>=inspector->geometry().top() ||
               content->isHidden())
                throw std::runtime_error("Default layout must stack Outliner and Details beside the viewport");
            // Keep both panels visible. Check real Qt layout at a normal
            // desktop size and at a constrained laptop-height window.
            for(auto const size:{QSize(1150,720),QSize(900,460)}) {
                window->resize(size);
                content->show();
                inspector->show();
                content->raise();
                inspector->raise();
                QElapsedTimer layoutAnimation;
                layoutAnimation.start();
                while(layoutAnimation.elapsed()<250) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                    QThread::msleep(10);
                }
                auto const rectFor=[](QWidget* widget) {
                    return QRect(widget->mapToGlobal(QPoint(0,0)),widget->size());
                };
                QRect const windowRect=rectFor(window.get());
                QRect const detailsRect=rectFor(panel);
                QRect const contentRect=rectFor(content->widget());
                if(window->size()!=size || window->centralWidget()->height()<100)
                    throw std::runtime_error(QString(
                        "Editor could not fit %1x%2 (actual %3x%4, viewport height %5)")
                        .arg(size.width()).arg(size.height()).arg(window->width())
                        .arg(window->height()).arg(window->centralWidget()->height()).toStdString());
                if(inspector->isFloating() || !inspector->isVisible() ||
                   !content->isVisible() || detailsRect.intersects(contentRect) ||
                   !windowRect.contains(detailsRect) || !windowRect.contains(contentRect))
                    throw std::runtime_error(QString(
                        "Inspector/Content Browser split invalid at %1x%2: "
                        "Details %3,%4 %5x%6 (visible %7), Content %8,%9 %10x%11 (visible %12)")
                        .arg(window->width()).arg(window->height())
                        .arg(detailsRect.x()).arg(detailsRect.y())
                        .arg(detailsRect.width()).arg(detailsRect.height()).arg(inspector->isVisible())
                        .arg(contentRect.x()).arg(contentRect.y())
                        .arg(contentRect.width()).arg(contentRect.height()).arg(content->isVisible())
                        .toStdString());
                if(scroll->viewport()->height()<64)
                    throw std::runtime_error("Scrollable Inspector viewport collapsed");
                if(scroll->verticalScrollBar()->maximum()<=0)
                    throw std::runtime_error("Constrained Details panel has no vertical scrolling");
                componentsSection->setChecked(false);
                jump->trigger();
                QCoreApplication::processEvents(QEventLoop::AllEvents,40);
                QRect const viewportRect=rectFor(scroll->viewport());
                if(!componentsSection->isChecked() || !components->isVisible() ||
                   !viewportRect.intersects(rectFor(componentsSection)))
                    throw std::runtime_error("Go to Group did not reveal the Components section");
                if(!apply->isVisible() || !detailsRect.contains(rectFor(apply)) ||
                   viewportRect.intersects(rectFor(apply)))
                    throw std::runtime_error("Apply button is outside the fixed inspector footer");
            }
            passed=true;
        }catch(std::exception const& e) {error=QString::fromUtf8(e.what());}
        std::cout<<"Qt Inspector dock scrolling/no-overlap: "
                 <<(passed?"PASS":"FAIL");
        if(!error.isEmpty())std::cout<<" "<<error.toStdString();
        std::cout<<std::endl;
        return passed?0:18;
    }
    if(parser.isSet(contentDockSmoke)) {
        QTemporaryDir sandbox;
        bool ok=sandbox.isValid();
        QString diagnostic;
        try {
            if(!ok)throw std::runtime_error("Cannot create editor dock smoke project");
            auto const alpha=sandbox.path()+"/Alpha";
            auto const beta=sandbox.path()+"/Beta";
            for(auto const& name:{alpha,beta})
                if(!QDir().mkpath(name+"/assets/scripts"))
                    throw std::runtime_error("Cannot create project content folders");
            auto writeScript=[](QString const& file) {
                QFile stream(file);
                if(!stream.open(QIODevice::WriteOnly) ||
                   stream.write("// NorthStar script\\n")<0)
                    throw std::runtime_error("Cannot write script fixture");
            };
            writeScript(alpha+"/assets/scripts/alpha.js");
            writeScript(alpha+"/assets/scripts/other.js");
            writeScript(beta+"/assets/scripts/beta.js");
            // Model two independent VFS roots. The project may switch,
            // but shared engine assets remain visible without copying.
            auto const shared=sandbox.path()+"/EngineShared";
            if(!QDir().mkpath(shared+"/models/weapon") ||
               !QDir().mkpath(alpha+"/assets/models/weapon"))
                throw std::runtime_error("Cannot create shared engine fixture");
            writeScript(shared+"/models/weapon/pistol.ydd");
            writeScript(alpha+"/assets/models/weapon/pistol.ydd");
            auto const alphaScene=alpha+"/main.nscn";
            auto const betaScene=beta+"/main.nscn";
            northstarcpp::save_scene(northstarcpp::make_startup_scene(),
                std::filesystem::u8path(alphaScene.toUtf8().toStdString()));
            northstarcpp::save_scene(northstarcpp::make_startup_scene(),
                std::filesystem::u8path(betaScene.toUtf8().toStdString()));
            auto* browser=window->contentBrowser();
            auto* dock=window->findChild<QDockWidget*>("contentDock");
            auto* show=window->findChild<QAction*>("showContentBrowserAction");
            auto* findActor=window->findChild<QAction*>(
                "findSelectedActorAssetAction");
            auto* chooser=browser?browser->findChild<QToolButton*>(
                "contentRootChooser"):nullptr;
            if(!browser || !dock || dock->widget()!=browser ||
               browser->parentWidget()!=dock || !show || !findActor ||
               !chooser || !browser->editorDockMode())
                throw std::runtime_error("Engine ContentBrowser was not docked");
            if(findActor->shortcut()!=QKeySequence(Qt::CTRL|Qt::Key_B) ||
               findActor->shortcutContext()!=Qt::WindowShortcut)
                throw std::runtime_error("Find Actor Asset default shortcut is not Ctrl+B");
            bool indexComplete=false;
            bool indexFailed=false;
            auto indexConnection=QObject::connect(browser,
                &northstarcpp::editor::QtContentBrowser::indexReport,
                window.get(),[&](quint64,int,int,qint64,QString status) {
                    if(status=="PASS")indexComplete=true;
                    if(status=="FAIL")indexFailed=true;
                });
            browser->setSharedContentRoot(shared);
            auto* roots=browser->findChild<QTreeWidget*>("folderTree");
            auto* addAsset=browser->findChild<QToolButton*>("browserAddAsset");
            auto* importAsset=browser->findChild<QToolButton*>("browserImportAsset");
            QElapsedTimer treeWait;treeWait.start();
            while(roots && !indexComplete && !indexFailed &&
                  treeWait.elapsed()<20000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                QThread::msleep(8);
            }
            QObject::disconnect(indexConnection);
            if(!roots || roots->topLevelItemCount()!=3 ||
               roots->topLevelItem(0)->text(0)!="Project Assets" ||
               roots->topLevelItem(1)->text(0)!="Engine Shared Assets" ||
               !addAsset || !importAsset) {
                std::ostringstream detail;
                detail<<"Project and Engine asset roots are not independent tree entries"
                      <<" count="<<(roots?roots->topLevelItemCount():-1);
                if(roots)for(int index=0;index<roots->topLevelItemCount();++index)
                    detail<<" root["<<index<<"]="
                          <<roots->topLevelItem(index)->text(0).toStdString();
                detail<<" addAsset="<<(addAsset!=nullptr)
                      <<" importAsset="<<(importAsset!=nullptr);
                throw std::runtime_error(detail.str());
            }
            if(dock->features().testFlag(QDockWidget::DockWidgetFloatable) ||
               dock->allowedAreas().testFlag(Qt::TopDockWidgetArea) ||
               !chooser->isHidden())
                throw std::runtime_error(
                    "Editor Content Browser can float or choose an external root");
            show->trigger();
            QCoreApplication::processEvents();
            if(dock->isFloating() || !dock->isVisible() ||
               window->dockWidgetArea(dock)==Qt::NoDockWidgetArea) {
                std::ostringstream detail;
                detail<<"Content Browser not visible within Editor docking layout"
                      <<" floating="<<dock->isFloating()
                      <<" visible="<<dock->isVisible()
                      <<" hidden="<<dock->isHidden()
                      <<" area="<<int(window->dockWidgetArea(dock))
                      <<" editorVisible="<<window->isVisible()
                      <<" dockGeometry="<<dock->geometry().width()
                      <<"x"<<dock->geometry().height();
                throw std::runtime_error(detail.str());
            }
            if(!window->openScene(alphaScene))
                throw std::runtime_error("Could not open Alpha project scene");
            auto const waitAsset=[&](QString const& target) {
                QElapsedTimer elapsed;elapsed.start();
                while(elapsed.elapsed()<9000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,25);
                    if(browser->recordCount()>0) {
                        browser->revealAsset(target);
                        QCoreApplication::processEvents();
                        if(browser->selectedAsset()==target)
                            return true;
                    }
                    QThread::msleep(10);
                }
                return false;
            };
            if(browser->contentRoot()!=QDir::cleanPath(
                alpha+"/assets") || !waitAsset("scripts/alpha.js"))
                throw std::runtime_error(
                    "Alpha project content did not appear in Editor dock");
            browser->selectAssetSource(true);
            if(!browser->viewingSharedAssets() ||
               browser->sharedContentRoot()!=QDir::cleanPath(shared) ||
               !waitAsset("models/weapon/pistol.ydd"))
                throw std::runtime_error(
                    "Shared engine assets were not visible in the separate root");
            if(!waitAsset("engine-api://scripts/northstar/bootstrap.js") ||
               !waitAsset("engine-api://scripts/ui/UI.js"))
                throw std::runtime_error(
                    "Compiled engine API scripts missing from read-only Asset Browser");
            if(addAsset->isEnabled() || importAsset->isEnabled())
                throw std::runtime_error(
                    "Shared engine assets unexpectedly allow project mutations");
            if(!waitAsset("models/weapon/pistol.ydd") || !browser->viewingSharedAssets())
                throw std::runtime_error("Shared copy of the shadowed asset was not indexed");
            window->showContentBrowser("models/weapon/pistol.ydd");
            if(browser->viewingSharedAssets() ||
               browser->selectedAsset()!="models/weapon/pistol.ydd")
                throw std::runtime_error("Scene asset navigation ignored the project override");
            browser->selectAssetSource(false);
            if(!waitAsset("scripts/alpha.js") || browser->viewingSharedAssets())
                throw std::runtime_error(
                    "Project assets were not restored after browsing engine assets");
            auto* drawer=window->findChild<QAction*>("toggleContentDrawerAction");
            auto* drawerButton=window->findChild<QToolButton*>("contentDrawerButton");
            auto* newTab=window->findChild<QAction*>("newContentBrowserTabAction");
            if(!drawer || !drawerButton || drawerButton->defaultAction()!=drawer || !newTab)
                throw std::runtime_error("Missing shared drawer/browser-tab actions");
            auto* overlay=window->findChild<QWidget*>("contentDrawerOverlay");
            if(!overlay || overlay->isVisible())
                throw std::runtime_error("Content Drawer overlay not initially hidden");
            dock->show();dock->raise();QCoreApplication::processEvents();
            drawer->trigger();QCoreApplication::processEvents();
            if(!overlay->isVisible() || !dock->isVisible() ||
               overlay->geometry().bottom()>window->height())
                throw std::runtime_error("Content Drawer did not overlay the editor");
            drawer->trigger();QCoreApplication::processEvents();
            if(overlay->isVisible())
                throw std::runtime_error("Content Drawer did not close");
            drawer->trigger();QCoreApplication::processEvents();
            auto* outside=window->centralWidget();
            if(!outside)throw std::runtime_error("Editor central view missing");
            QMouseEvent outsidePress(QEvent::MouseButtonPress,QPointF(5,5),
                QPointF(outside->mapToGlobal(QPoint(5,5))),
                Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(outside,&outsidePress);
            QCoreApplication::processEvents();
            if(overlay->isVisible())
                throw std::runtime_error("Content Drawer did not dismiss outside click");
            drawerButton->click();
            if(!overlay->isVisible())
                throw std::runtime_error("Content Drawer footer button did not open the overlay");
            QMouseEvent buttonPress(QEvent::MouseButtonPress,QPointF(4,4),
                QPointF(drawerButton->mapToGlobal(QPoint(4,4))),
                Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(drawerButton,&buttonPress);
            if(!overlay->isVisible())
                throw std::runtime_error("Drawer dismissed before the footer button could toggle it");
            QMouseEvent buttonRelease(QEvent::MouseButtonRelease,QPointF(4,4),
                QPointF(drawerButton->mapToGlobal(QPoint(4,4))),
                Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(drawerButton,&buttonRelease);
            if(overlay->isVisible())
                throw std::runtime_error("Content Drawer footer button did not close the overlay");

            auto* selectMode=window->findChild<QAction*>("selectEditorModeAction");
            auto* landscapeMode=window->findChild<QAction*>("landscapeEditorModeAction");
            auto* modeButton=window->findChild<QToolButton*>("editorModeButton");
            if(!selectMode || !landscapeMode || !modeButton)
                throw std::runtime_error("Missing editor mode picker");
            landscapeMode->trigger();
            auto* landscapeDock=window->findChild<QDockWidget*>("northstarLandscapeDock");
            if(!landscapeDock || landscapeDock->isHidden() ||
               window->dockWidgetArea(landscapeDock)!=Qt::LeftDockWidgetArea ||
               !landscapeMode->isChecked() || modeButton->text()!="Landscape")
                throw std::runtime_error("Landscape mode did not open its left dock");
            selectMode->trigger();
            if(!landscapeDock->isHidden() || !selectMode->isChecked() ||
               modeButton->text()!="Select")
                throw std::runtime_error("Select mode did not dismiss Landscape tools");
            landscapeMode->trigger();
            if(window->findChild<QDockWidget*>("northstarLandscapeDock")!=landscapeDock ||
               landscapeDock->isHidden())
                throw std::runtime_error("Returning to Landscape lost the working panel");
            newTab->trigger();QCoreApplication::processEvents();
            auto* secondaryDock=window->findChild<QDockWidget*>("contentDockInstance2");
            auto* secondary=secondaryDock?
                qobject_cast<northstarcpp::editor::QtContentBrowser*>(
                    secondaryDock->widget()):nullptr;
            if(!secondary || secondary->isVisible()==false ||
               secondaryDock->isFloating() ||
               secondary->contentRoot()!=browser->contentRoot() ||
               secondary->sharedContentRoot()!=browser->sharedContentRoot())
                throw std::runtime_error("Independent Content Browser not docked");
            drawer->trigger();QCoreApplication::processEvents();
            auto* dockDrawer=overlay->findChild<QPushButton*>("contentDrawerDockInLayout");
            auto* transientBrowser=overlay->findChild<northstarcpp::editor::QtContentBrowser*>("contentDrawerBrowser");
            if(!dockDrawer || !transientBrowser || !overlay->isVisible())
                throw std::runtime_error("Content Drawer docking control missing");
            auto waitCatalog=[](northstarcpp::editor::QtContentBrowser* content) {
                QElapsedTimer elapsed;elapsed.start();
                while(content && !content->catalogReady() && elapsed.elapsed()<9000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,25);
                    QThread::msleep(8);
                }
                return content && content->catalogReady();
            };
            auto selectFilteredRow=[](northstarcpp::editor::QtContentBrowser* content) {
                auto* grid=content->findChild<QListView*>("assetGrid");
                if(!grid || content->visibleCount()!=1)
                    throw std::runtime_error("Filtered drawer fixture did not have one asset");
                grid->setCurrentIndex(grid->model()->index(0,0));
            };
            auto sameView=[](auto const& a,auto const& b) {
                return a.sharedAssets==b.sharedAssets && a.folder==b.folder &&
                    a.searchText==b.searchText && a.typeFilter==b.typeFilter &&
                    a.collection==b.collection && a.selection==b.selection &&
                    a.sortOrder==b.sortOrder;
            };
            if(!waitCatalog(transientBrowser))
                throw std::runtime_error("Content Drawer index did not finish");
            transientBrowser->selectAssetSource(true);
            transientBrowser->browseTo("models/weapon");
            transientBrowser->setSearchText("name:pistol");
            transientBrowser->setTypeFilter("Meshes");
            auto* drawerSort=transientBrowser->findChild<QComboBox*>("assetSortOrder");
            if(!drawerSort)throw std::runtime_error("Drawer sort control missing");
            drawerSort->setCurrentIndex(1);
            selectFilteredRow(transientBrowser);
            auto const drawerState=transientBrowser->captureViewState();
            if(drawerState.folder!="models/weapon" ||
               drawerState.selection!="models/weapon/pistol.ydd" ||
               drawerState.typeFilter!="Meshes")
                throw std::runtime_error("Drawer navigation fixture was incomplete");
            // Promote while both browsers can still have an outstanding scan.
            // Filters must remain intact when the selected mount completes.
            transientBrowser->refresh();
            dockDrawer->click();
            auto* promotedDock=window->findChild<QDockWidget*>("contentDockInstance3");
            auto* promoted=promotedDock?
                qobject_cast<northstarcpp::editor::QtContentBrowser*>(promotedDock->widget()):nullptr;
            if(!promoted || !waitCatalog(promoted) || overlay->isVisible() ||
               promotedDock->isFloating() || !promoted->isVisible() ||
               promoted->contentRoot()!=browser->contentRoot() ||
               !sameView(promoted->captureViewState(),drawerState) ||
               promoted->currentSelection()!="models/weapon/pistol.ydd")
                throw std::runtime_error("Dock in Layout lost source, folder, filters or selection");

            // The same transfer API must retain a project-only selection and
            // must not resolve it from Project when Shared is explicitly selected.
            browser->setSearchText("name:alpha");
            browser->setTypeFilter("Scripts");
            selectFilteredRow(browser);
            auto const projectView=browser->captureViewState();
            secondary->refresh();
            secondary->restoreViewState(projectView);
            if(!waitCatalog(secondary) ||
               !sameView(secondary->captureViewState(),projectView) ||
               secondary->currentSelection()!="scripts/alpha.js")
                throw std::runtime_error("Deferred project browser state was not restored");
            auto broadProject=projectView;
            broadProject.searchText.clear();
            secondary->refresh();
            secondary->restoreViewState(broadProject);
            auto* secondaryGrid=secondary->findChild<QListView*>("assetGrid");
            auto* secondaryModel=secondaryGrid?secondaryGrid->model():nullptr;
            QModelIndex newerSelection;
            if(secondaryModel) {
                for(int row=0;row<secondaryModel->rowCount();++row) {
                    auto const index=secondaryModel->index(row,0);
                    if(index.data(Qt::DisplayRole).toString()=="other.js") {
                        newerSelection=index;break;
                    }
                }
            }
            if(!newerSelection.isValid())
                throw std::runtime_error("Newer row selection fixture was missing");
            secondaryGrid->setCurrentIndex(newerSelection);
            if(!waitCatalog(secondary) ||
               secondary->currentSelection()!="scripts/other.js")
                throw std::runtime_error("Deferred browser restore overrode a newer row selection");
            auto unavailableShared=projectView;
            unavailableShared.sharedAssets=true;
            secondary->restoreViewState(unavailableShared);
            if(!secondary->viewingSharedAssets() ||
               !secondary->currentSelection().isEmpty() ||
               secondary->captureViewState().searchText!="name:alpha")
                throw std::runtime_error("View restoration crossed asset mounts or cleared filters");
            // Explicit navigation wins over an outstanding selection restore.
            secondary->refresh();
            secondary->restoreViewState(projectView);
            secondary->browseTo({});
            if(!waitCatalog(secondary) || !secondary->currentFolder().isEmpty() ||
               !secondary->currentSelection().isEmpty())
                throw std::runtime_error("Deferred view selection overrode newer navigation");
            browser->setSearchText({});
            browser->setTypeFilter("All Assets");
            secondary->setSearchText("name:alpha");
            if(!window->openScene(betaScene))
                throw std::runtime_error("Could not switch to Beta project scene");
            if(window->findChild<QDockWidget*>("northstarLandscapeDock") ||
               !selectMode->isChecked())
                throw std::runtime_error("Landscape mode retained the previous project's tools");
            if(secondary->contentRoot()!=QDir::cleanPath(beta+"/assets"))
                throw std::runtime_error("Secondary Content Browser did not follow project switch");
            if(browser->contentRoot()!=QDir::cleanPath(beta+"/assets"))
                throw std::runtime_error(
                    "Content Browser did not switch to the new project root");
            // Activation happens before the background catalog finishes:
            // defer reveal until the new engine catalog is ready.
            window->showContentBrowser("scripts/beta.js");
            if(!waitAsset("scripts/beta.js") ||
               browser->selectedAsset()=="scripts/alpha.js")
                throw std::runtime_error(
                    "Content Browser showed a stale project or lost deferred reveal");
            browser->setProjectScene({});
            QCoreApplication::processEvents();
            if(!browser->contentRoot().isEmpty() ||
               browser->recordCount()!=0 || !browser->selectedAsset().isEmpty())
                throw std::runtime_error(
                    "Empty scene incorrectly indexed the process working directory");
            browser->selectAssetSource(true);
            if(!waitAsset("models/weapon/pistol.ydd"))
                throw std::runtime_error(
                    "Closing the project also incorrectly unmounted shared engine assets");
            browser->setSharedContentRoot({});
            if(!browser->catalogReady() || browser->recordCount()!=0 ||
               !browser->currentSelection().isEmpty())
                throw std::runtime_error("Empty browser index did not reach the ready state");
            for(auto* top:QApplication::topLevelWidgets())
                if(top->objectName()=="northstarAssetBrowserWindow")
                    throw std::runtime_error(
                        "Separate Content Browser window launched from Qt Editor");
            if(!window->close())
                throw std::runtime_error("Failed to close QA Editor for layout save");
            QCoreApplication::processEvents();
            auto restoredWindow=std::make_unique<northstarcpp::editor::QtEditorWindow>();
            auto* restoredTab=restoredWindow->findChild<QDockWidget*>(
                "contentDockInstance2");
            if(!restoredTab ||
               restoredWindow->dockWidgetArea(restoredTab)==Qt::NoDockWidgetArea ||
               restoredTab->isFloating())
                throw std::runtime_error(
                    "Second Content Browser tab layout was not restored");
            ok=true;
        } catch(std::exception const& e) {
            ok=false;diagnostic=QString::fromUtf8(e.what());
        }
        std::cout<<"Qt Editor Content Browser dock/project index/asset reveal: "
                 <<(ok?"PASS":"FAIL");
        if(!diagnostic.isEmpty())std::cout<<" "<<diagnostic.toStdString();
        std::cout<<std::endl;
        return ok?0:15;
    }
    if(parser.isSet(cameraStudioSmoke)) {
        QTemporaryDir project;
        bool ok=project.isValid();
        QString error;
        try {
            if(!ok)throw std::runtime_error("No temporary camera project");
            auto const root=std::filesystem::u8path(
                (project.path()+"/assets").toUtf8().toStdString());
            auto* viewport=window->findChild<
                northstarcpp::editor::QtEditorViewport*>();
            if(!viewport)
                throw std::runtime_error("Qt Editor Viewport not available");
            if(!window->findChild<QAction*>("openCameraStudioAction"))
                throw std::runtime_error("Camera Studio View action absent");
            northstarcpp::editor::openCameraStudio(window.get(),viewport,root);
            QCoreApplication::processEvents();
            auto* dialog=window->findChild<QDialog*>("northstarCameraStudio");
            if(!dialog)
                throw std::runtime_error("Camera Studio dialog did not open");
            auto* id=dialog->findChild<QLineEdit*>("cameraPresetSource");
            auto* x=dialog->findChild<QDoubleSpinBox*>("cameraPresetField0");
            auto* fov=dialog->findChild<QDoubleSpinBox*>("cameraPresetField6");
            auto* priority=dialog->findChild<QSpinBox*>("cameraPresetPriority");
            auto* blend=dialog->findChild<QDoubleSpinBox*>("cameraPresetBlend");
            auto* preview=dialog->findChild<QPushButton*>("cameraPresetPreview");
            auto* store=dialog->findChild<QPushButton*>("cameraPresetStore");
            auto* save=dialog->findChild<QPushButton*>("cameraPresetSave");
            auto* reload=dialog->findChild<QPushButton*>("cameraPresetReload");
            if(!id||!x||!fov||!priority||!blend||
               !preview||!store||!save||!reload)
                throw std::runtime_error("Camera Studio controls not ready");
            id->setText("cinematic.qt_smoke");
            x->setValue(27.5);
            fov->setValue(58.0);
            priority->setValue(70);
            blend->setValue(.4);
            preview->click();
            QCoreApplication::processEvents();
            if(std::abs(viewport->camera().pose.position.x-27.5f)>.01f ||
               std::abs(viewport->camera().pose.fov_y_degrees-58.f)>.01f)
                throw std::runtime_error("Camera Studio preview did not drive viewport");
            store->click();
            save->click();
            QCoreApplication::processEvents();
            auto file=root/"gameplay"/"camera_presets.json";
            QFile disk(QString::fromUtf8(file.u8string().c_str()));
            if(!disk.open(QIODevice::ReadOnly))
                throw std::runtime_error("Camera Studio did not create project preset");
            auto bytes=disk.readAll();
            auto presets=northstarcpp::parse_camera_presets(std::string(
                bytes.constData(),std::size_t(bytes.size())));
            if(presets.size()!=1 ||
               presets.front().source!="cinematic.qt_smoke" ||
               presets.front().priority!=70 ||
               std::abs(presets.front().pose.position.x-27.5f)>.01f ||
               std::abs(presets.front().pose.fov_y_degrees-58.f)>.01f)
                throw std::runtime_error("Studio save/codec project roundtrip failed");
            reload->click();
            QCoreApplication::processEvents();
            auto* picker=dialog->findChild<QComboBox*>("cameraPresetPicker");
            if(!picker || picker->count()!=1 ||
               picker->currentText()!="cinematic.qt_smoke")
                throw std::runtime_error("Camera Studio reload did not preserve asset");

            auto* editTuning=dialog->findChild<QPushButton*>("cameraTuningOpen");
            if(!editTuning)
                throw std::runtime_error("Gameplay Camera Tuning action missing");
            editTuning->click();
            QCoreApplication::processEvents();
            auto* tuning=dialog->findChild<QDialog*>("northstarCameraTuning");
            if(!tuning)
                throw std::runtime_error("Gameplay Camera Tuning dialog missing");
            auto* frequency=tuning->findChild<QDoubleSpinBox*>("cameraTuningField9");
            auto* collisionRadius=tuning->findChild<QDoubleSpinBox*>(
                "cameraTuningField12");
            auto* tuningSave=tuning->findChild<QPushButton*>("cameraTuningSave");
            if(!frequency||!collisionRadius||!tuningSave)
                throw std::runtime_error("Gameplay tuning fields are incomplete");
            frequency->setValue(3.7);
            collisionRadius->setValue(.31);
            tuningSave->click();
            QCoreApplication::processEvents();
            auto tuningPath=root/"gameplay"/"camera.json";
            QFile tuningFile(QString::fromUtf8(tuningPath.u8string().c_str()));
            if(!tuningFile.open(QIODevice::ReadOnly))
                throw std::runtime_error("Gameplay Camera Tuning did not save");
            auto config=tuningFile.readAll();
            auto parsed=northstarcpp::parse_camera_settings(
                std::string(config.constData(),std::size_t(config.size())));
            if(std::abs(parsed.follow_spring_frequency_hz-3.7f)>.001f ||
               std::abs(parsed.collision_radius-.31f)>.001f)
                throw std::runtime_error(
                    "Gameplay Camera Tuning save did not retain native fields");
            dialog->close();
            ok=true;
        }catch(std::exception const& e) {
            ok=false;
            error=QString::fromUtf8(e.what());
        }
        std::cout<<"Qt Camera Studio Viewport/VFS/atomic-save: "
                 <<(ok?"PASS":"FAIL");
        if(!error.isEmpty())std::cout<<" "<<error.toStdString();
        std::cout<<std::endl;
        return ok?0:14;
    }

    if(parser.isSet(materialPreviewGpuSmoke)) {
        QTemporaryDir project;
        if(!project.isValid())return 10;
        northstarcpp::editor::MaterialGpuPreview preview(
            std::filesystem::u8path(project.path().toUtf8().toStdString()));
        preview.resize(620,560);
        preview.show();
        QJsonObject descriptor{
            {"schema",1},{"name","GpuPreviewAcceptance"},
            {"shader","standard_lit"},{"base_color","#a0b4c8"},
            {"roughness",0.4},{"metallic",0.18},
            {"graph",QJsonObject{
                {"nodes",QJsonArray{QJsonObject{
                    {"id","base"},{"op","parameter"},
                    {"parameter","base_color"},{"x",-140},{"y",100}
                }}},
                {"outputs",QJsonObject{{"base_color","base"}}}
            }}
        };
        preview.setMaterial(descriptor);
        QCoreApplication::processEvents();
        preview.start();
        QCoreApplication::processEvents();
        auto* previewViewport=preview.findChild<
            northstarcpp::editor::QtEditorViewport*>("materialGpuPreviewViewport");
        auto* grid=preview.findChild<QCheckBox*>("materialPreviewGrid");
        bool const orbit=previewViewport && previewViewport->orbitMode();
        if(previewViewport)previewViewport->setOrbitAngles(.35f,-.25f);
        if(grid)grid->setChecked(true);
        auto* intensity=preview.findChild<QDoubleSpinBox*>(
            "materialPreviewLightIntensity");
        if(intensity)intensity->setValue(6.0);
        QCoreApplication::processEvents();
        bool const ok=preview.gpuActive() && orbit && grid && grid->isChecked() &&
            intensity && intensity->value()==6.0 && previewViewport->renderGpuNow();
        std::cout<<"Material GPU Preview: "<<(ok?"PASS":"FAIL")
                 <<" | "<<preview.diagnostic().toStdString()<<std::endl;
        return ok?0:11;
    }
    if(parser.isSet(materialInstanceSmoke)) {
        QTemporaryDir project;
        bool ok=false;
        try {
            if(!project.isValid())
                throw std::runtime_error("No temporary project");
            auto const root=std::filesystem::u8path(
                (project.path()+"/assets").toUtf8().toStdString());
            namespace ma=northstarcpp::editor::material_authoring;
            QJsonObject base{
                {"schema",1},{"name","Base"},{"shader","standard_lit"},
                {"base_color","#8090a0"},{"metallic",0.2},{"roughness",0.7}};
            base["graph"]=QJsonObject{
                {"nodes",QJsonArray{
                    QJsonObject{{"id","red"},{"op","color"},
                        {"value",QJsonArray{1.,0.,0.,1.}}},
                    QJsonObject{{"id","blue"},{"op","color"},
                        {"value",QJsonArray{0.,0.,1.,1.}}},
                    QJsonObject{{"id","pick"},{"op","static_switch"},
                        {"parameter","RedVariant"},{"value",false},
                        {"a","red"},{"b","blue"}}
                }},
                {"outputs",QJsonObject{{"base_color","pick"}}}
            };
            ma::save_descriptor(root,"Materials/Base.ymat",base);
            QString const a=ma::create_material_instance(root,
                "Materials/Base.ymat","TestInstance");
            if(!ma::is_material(a) ||
               northstarcpp::editor::kind_from_extension(
                   std::filesystem::u8path(a.toUtf8().toStdString()))!=
                   northstarcpp::editor::AssetKind::material)
                throw std::runtime_error("Material Instance not indexed");
            auto instance=ma::load_material_instance(root,a);
            QJsonObject over{{"metallic",0.92},
                {"static_switches",QJsonObject{{"RedVariant",true}}}};
            instance["overrides"]=over;
            ma::save_material_instance(root,a,instance);
            auto inherited=ma::resolve_material_instance(root,a);
            if(std::abs(inherited.value("metallic").toDouble()-0.92)>0.00001 ||
               std::abs(inherited.value("roughness").toDouble()-0.7)>0.00001 ||
               inherited.value("base_color").toString()!="#8090a0" ||
               !inherited.value("graph").toObject().value("static_switches")
                   .toObject().value("RedVariant").toBool())
                throw std::runtime_error("Material Instance inheritance failed");
            northstarcpp::AssetStore assets;
            assets.mount_directory("",root);
            auto gpuMaterial=northstarcpp::load_material_definition(
                assets,a.toUtf8().toStdString());
            if(std::abs(gpuMaterial.metallic-0.92f)>0.0001f ||
               std::abs(gpuMaterial.roughness-0.7f)>0.0001f ||
               gpuMaterial.graph_shader_defines.find(
                   "float4(1.00000000,0.00000000,0.00000000,1.00000000)")==std::string::npos ||
               gpuMaterial.graph_shader_defines.find(
                   "float4(0.00000000,0.00000000,1.00000000,1.00000000)")!=std::string::npos)
                throw std::runtime_error("Material Instance runtime GPU factors wrong");
            QString const b=ma::create_material_instance(root,a,"ChildInstance");
            auto parent=ma::load_material_instance(root,a);
            parent["parent"]=b;
            bool rejected=false;
            try {
                ma::save_material_instance(root,a,parent);
            }catch(std::exception const&) {rejected=true;}
            if(!rejected || ma::load_material_instance(root,a).value("parent")
                             .toString()!="Materials/Base.ymat")
                throw std::runtime_error("Instance cycle not rejected atomically");
            ok=true;
        }catch(std::exception const& e){
            std::cerr<<"Material Instance smoke: "<<e.what()<<std::endl;
        }
        std::cout<<"Material Instance source/override/cycle: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:12;
    }
    if(parser.isSet(materialGraphSmoke)) {
        QTemporaryDir project;
        bool ok=project.isValid();
        QString diagnostic;
        try {
            if(!ok)throw std::runtime_error("Cannot create test content root");
            // The test exercises real Qt Graph Editor and descriptor
            // validation without requiring a swapchain or an installed GPU.
            northstarcpp::editor::MaterialGraphEditor graph;
            if(graph.enabled())throw std::runtime_error("Graph opt-in lost");
            graph.addAt(QPointF(25,260));
            int const sourcePin=graph.pinAt(QPointF(237,304));
            int const outputPin=graph.pinAt(QPointF(625,140));
            if(sourcePin<0 || outputPin<0)
                throw std::runtime_error("Graph pins were not created");
            graph.connectPins(sourcePin,outputPin);
            if(graph.graph().value("outputs").toObject()
                .value("base_color").toString()!="node_1")
                throw std::runtime_error("Graph wire binding was not serialized");
            if(!graph.enabled() || !graph.validate(&diagnostic))
                throw std::runtime_error("Graph editor emitted invalid JSON");
            auto authored=graph.graph();
            if(authored.value("nodes").toArray().size()!=2)
                throw std::runtime_error("Graph node addition was not serialized");
            auto* canvas=graph.findChild<QGraphicsView*>("materialGraphCanvas");
            if(!canvas)throw std::runtime_error("Material Graph canvas not present");
            bool selected=false;
            for(auto* item:canvas->scene()->items()) {
                if(item->flags()&QGraphicsItem::ItemIsSelectable) {
                    item->setSelected(true);selected=true;break;
                }
            }
            if(!selected)throw std::runtime_error("Cannot select a graph node");
            graph.copySelection();
            graph.pasteSelection();
            authored=graph.graph();
            if(authored.value("nodes").toArray().size()!=3 ||
               !graph.validate(&diagnostic))
                throw std::runtime_error("Graph clipboard roundtrip invalid");
            graph.createCommentGroup();
            authored=graph.graph();
            if(authored.value("groups").toArray().size()!=1 ||
               !graph.validate(&diagnostic))
                throw std::runtime_error("Graph comment grouping invalid");
            auto before=authored.value("groups").toArray()[0].toObject();
            auto const members=before.value("members").toArray();
            if(members.isEmpty())
                throw std::runtime_error("Comment group has no member nodes");
            QString const groupedNode=members.at(0).toString();
            auto lookupX=[&](QJsonObject const& data)->double {
                for(auto const& raw:data.value("nodes").toArray()) {
                    auto const node=raw.toObject();
                    if(node.value("id").toString()==groupedNode)
                        return node.value("x").toDouble();
                }
                throw std::runtime_error("Comment group member missing");
            };
            double const memberX=lookupX(authored);
            bool moved=false;
            for(auto* item:canvas->scene()->items()) {
                auto* box=dynamic_cast<QGraphicsRectItem*>(item);
                if(!box || box->pen().style()!=Qt::DashLine)continue;
                box->setPos(box->pos()+QPointF(24.,12.));
                moved=true;break;
            }
            if(!moved)throw std::runtime_error("Graph group was not rendered");
            graph.moveFinished();
            authored=graph.graph();
            auto after=authored.value("groups").toArray()[0].toObject();
            if(after.value("x").toDouble()!=before.value("x").toDouble()+24. ||
               after.value("y").toDouble()!=before.value("y").toDouble()+12. ||
               lookupX(authored)!=memberX+24.)
                throw std::runtime_error("Group/member transform not serialized");
            // Inspector is part of the material graph, not a separate modal.
            auto* inspector=graph.findChild<QWidget*>("materialGraphDetailsPanel");
            auto* snap=graph.findChild<QCheckBox*>("materialGraphSnapToGrid");
            auto* stats=graph.findChild<QLabel*>("materialGraphCompileStats");
            if(!inspector||!snap||!snap->isChecked()||!stats)
                throw std::runtime_error("Material Graph Details workspace incomplete");
            auto* nodePalette=graph.findChild<QComboBox*>("materialGraphNodePalette");
            if(!nodePalette || nodePalette->findData("scalar")<0)
                throw std::runtime_error("Scalar graph palette missing");
            nodePalette->setCurrentIndex(nodePalette->findData("scalar"));
            graph.addAt(QPointF(1168,360));
            canvas->scene()->clearSelection();
            bool pickedScalar=false;
            for(auto* item:canvas->scene()->items()) {
                if((item->flags()&QGraphicsItem::ItemIsSelectable) &&
                   std::abs(item->scenePos().x()-1168.)<.01 &&
                   std::abs(item->scenePos().y()-360.)<.01) {
                    item->setSelected(true);pickedScalar=true;break;
                }
            }
            if(!pickedScalar)
                throw std::runtime_error("Scalar graph selection missing");
            auto* value=graph.findChild<QDoubleSpinBox*>("materialGraphDetailScalar");
            if(!value)
                throw std::runtime_error("Material Node Details scalar absent");
            value->setValue(.625);
            QMetaObject::invokeMethod(value,"editingFinished",Qt::DirectConnection);
            QCoreApplication::processEvents();
            QCoreApplication::processEvents();
            bool preservedScalar=false;
            for(auto const& node:graph.graph().value("nodes").toArray()) {
                auto data=node.toObject();
                if(data.value("op").toString()=="scalar" &&
                   std::abs(data.value("value").toDouble()-.625)<.0001)
                    preservedScalar=true;
            }
            if(!preservedScalar || !graph.validate(&diagnostic))
                throw std::runtime_error("Graph Node Details value not persisted");
            authored=graph.graph();
            QJsonObject descriptor{
                {"schema",1},{"name","PreviewAcceptance"},
                {"shader","standard_lit"},{"base_color","#8090a0"},
                {"roughness",0.35},{"metallic",0.1},{"graph",authored}};
            northstarcpp::editor::MaterialGpuPreview preview(
                std::filesystem::u8path(project.path().toUtf8().toStdString()));
            if(!preview.stageForTest(descriptor,&diagnostic))
                throw std::runtime_error("Isolated material preview staging failed: "+
                    diagnostic.toStdString());
            QJsonObject invalid=descriptor;
            auto cycle=authored;
            QJsonArray badNodes{
                QJsonObject{{"id","loop"},{"op","one_minus"},{"a","loop"}}};
            cycle.insert("nodes",badNodes);
            cycle.insert("outputs",QJsonObject{{"base_color","loop"}});
            invalid.insert("graph",cycle);
            if(preview.stageForTest(invalid,&diagnostic))
                throw std::runtime_error("Cyclic graph accepted by descriptor validation");
            // Exercise the real debounced QtConcurrent worker (no GPU required).
            preview.setMaterial(invalid);
            QElapsedTimer elapsed;
            elapsed.start();
            while(!preview.diagnostic().contains("Graph compiler rejected") &&
                  elapsed.elapsed()<6000) {
                QCoreApplication::processEvents();
                QThread::msleep(8);
            }
            if(!preview.diagnostic().contains("Graph compiler rejected"))
                throw std::runtime_error("Async graph compiler did not report cycle");
            ok=true;
        } catch(std::exception const& e) {
            std::cerr<<"Material Graph smoke: "<<e.what()<<std::endl;
            ok=false;
        }
        std::cout<<"Qt Material Graph / isolated preview smoke: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:9;
    }
    if(parser.isSet(nativeUiSmoke)) {
        bool ok=false;
        try {
            QAction* action=nullptr;
            for(auto* entry:window->findChildren<QAction*>()) {
                if(entry->text()=="Native UI Preview") {action=entry;break;}
            }
            if(!action)throw std::runtime_error("Native UI Preview action unavailable");
            action->trigger();
            QCoreApplication::processEvents();
            auto* preview=dynamic_cast<northstarcpp::editor::NativeUIPreview*>(
                window->findChild<QWidget*>("nativeUiPreview"));
            if(!preview || !preview->isVisible())
                throw std::runtime_error("Native UI Preview not visible");
            auto result=preview->grab().toImage();
            if(result.isNull())
                throw std::runtime_error("UI raster widget returned empty image");
            bool nonempty=false;
            for(int y=0;y<result.height() && !nonempty;y+=4)
                for(int x=0;x<result.width();x+=4)
                    if(result.pixelColor(x,y)!=QColor(16,21,30)) {
                        nonempty=true;break;
                    }
            if(!nonempty)throw std::runtime_error("No rendered UI pixels");
            const QPoint local(24,80);
            QMouseEvent down(QEvent::MouseButtonPress,QPointF(local),
                QPointF(preview->mapToGlobal(local)),
                Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(preview,&down);
            QMouseEvent up(QEvent::MouseButtonRelease,QPointF(local),
                QPointF(preview->mapToGlobal(local)),
                Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(preview,&up);
            QCoreApplication::processEvents();
            if(preview->clickCount()!=1)
                throw std::runtime_error("Pointer click was not dispatched through engine.ui");
            ok=true;
        } catch(std::exception const& e) {
            std::cerr<<"Native UI smoke: "<<e.what()<<std::endl;
        }
        std::cout<<"Qt engine.ui.native preview: "<<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:19;
    }
    if(parser.isSet(cefOutlinerSmoke)) {
        bool ok=false;
        try {
            auto* toggle=window->findChild<QAction*>("outlinerCefToggle");
            if(!toggle)throw std::runtime_error("CEF World Outliner toggle missing");
            toggle->setChecked(true);
            QCoreApplication::processEvents();
            auto* preview=dynamic_cast<northstarcpp::editor::NativeUIPreview*>(
                window->findChild<QWidget*>("cefWorldOutliner"));
            if(!toggle->isChecked() || !preview || !preview->supportsHtmlCss() ||
               !preview->isVisible())
                throw std::runtime_error(
                    ("CEF Outliner provider/view not available: "+
                     window->statusBar()->currentMessage()).toStdString());
            // This is the real Qt Editor widget with Chromium OSR, not a
            // synthetic CEF test window. Allow the first asynchronous paint.
            QImage image;
            bool painted=false;
            for(int i=0;i<250 && !painted;++i) {
                QCoreApplication::processEvents();
                image=preview->grab().toImage();
                if(!image.isNull()) {
                    // CEF CSS theme has a distinctive dark-blue base.
                    for(int y=4;y<image.height()&&!painted;y+=8)
                        for(int x=4;x<image.width();x+=8) {
                            auto const c=image.pixelColor(x,y);
                            if(c.red()>80 && c.blue()>100) {
                                painted=true;break;
                            }
                        }
                }
                if(!painted)QThread::msleep(10);
            }
            if(!painted)throw std::runtime_error("No Chromium Outliner pixels");
            QDir().mkpath("out/qa/cef-player-20261120");
            image.save("out/qa/cef-player-20261120/cef_world_outliner_gui.png");
            // Prove the HTML data-action button calls the EXISTING Qt scene
            // selection handlers (rather than an unrelated browser model).
            auto* tree=window->findChild<QTreeWidget*>("actorTree");
            if(!tree)throw std::runtime_error("Authoritative actor tree missing");
            QTreeWidgetItem* expected=nullptr;
            for(QTreeWidgetItemIterator iter(tree);*iter;++iter) {
                auto* row=*iter;
                if(row->data(0,Qt::UserRole).toInt()>=0) {
                    expected=row;break;
                }
            }
            if(!expected)throw std::runtime_error("No actor to test CEF selection");
            const auto expectedId=expected->data(0,Qt::UserRole+1).toULongLong();
            tree->clearSelection();
            tree->setCurrentItem(nullptr);
            QCoreApplication::processEvents();
            // Header 40px + layer 29px: first actor row spans y≈70..98.
            const QPoint pick(80,84);
            QMouseEvent down(QEvent::MouseButtonPress,QPointF(pick),
                QPointF(preview->mapToGlobal(pick)),Qt::LeftButton,
                Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(preview,&down);
            QMouseEvent up(QEvent::MouseButtonRelease,QPointF(pick),
                QPointF(preview->mapToGlobal(pick)),Qt::LeftButton,
                Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(preview,&up);
            bool selected=false;
            for(int i=0;i<130 && !selected;++i) {
                QCoreApplication::processEvents();
                auto* item=tree->currentItem();
                selected=item && item->data(0,Qt::UserRole+1).toULongLong()
                               ==expectedId;
                if(!selected)QThread::msleep(10);
            }
            if(!selected)
                throw std::runtime_error("CEF HTML click did not select scene actor");
            toggle->setChecked(false);
            QCoreApplication::processEvents();
            toggle->setChecked(true);
            QCoreApplication::processEvents();
            if(!toggle->isChecked() || preview!=
               dynamic_cast<northstarcpp::editor::NativeUIPreview*>(
                   window->findChild<QWidget*>("cefWorldOutliner")))
                throw std::runtime_error("CEF World Outliner did not reuse its context");
            ok=true;
        }catch(std::exception const& e) {
            std::cerr<<"CEF World Outliner smoke: "<<e.what()<<std::endl;
        }
        std::cout<<"Qt Editor CEF World Outliner: "<<(ok?"PASS":"FAIL")
                 <<std::endl;
        return ok?0:57;
    }
    if(parser.isSet(smokeOutput)) {
        if(!parser.isSet(smoke)) {
            std::cerr<<"--smoke-output requires --smoke"<<std::endl;return 5;
        }
        bool ok=window->saveScene(parser.value(smokeOutput));
        QCoreApplication::processEvents();
        std::cout<<"Qt editor binary scene smoke: "<<(ok?"PASS":"FAIL")
                 <<std::endl;
        return ok?0:6;
    }
    if(parser.isSet(prefabGpuSmoke)) {
        bool const ok=window->runVisualPrefabGpuSmoke();
        std::cout<<"Qt visual prefab native GPU + ID picking: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:32;
    }
    if(parser.isSet(gpuSmoke)) {
        QTemporaryDir temp;
        bool ok=temp.isValid() && window->runGpuSmoke(temp.path());
        if(!ok)std::cerr<<"Qt GPU smoke failed: "<<window->statusBar()->currentMessage().toStdString()<<std::endl;
        QCoreApplication::processEvents();
        std::cout<<"Qt engine.render native GPU viewport: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:8;
    }
    if(parser.isSet(playerCheck)) {
        QTemporaryDir temp;
        bool const ok=temp.isValid() && window->runPlayerCheckSmoke(temp.path());
        // Flush queued editor notifications before the QA fixture is deleted
        // and the Qt window begins releasing its native child widgets.
        QCoreApplication::processEvents();
        std::cout<<"Qt Editor -> Player scene validation: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:7;
    }
    if(parser.isSet(pawnGuiSmoke)) {
        QTemporaryDir temp;
        bool const ok=temp.isValid() && window->runPawnSwitchGuiSmoke(temp.path());
        QCoreApplication::processEvents();
        std::cout<<"Qt two-Pawn auto-possess GUI / Ctrl+Z / Ctrl+Y: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:54;
    }
    if(parser.isSet(placeActorsSmoke)) {
        bool const ok=window->runPlaceActorsSmoke();
        QCoreApplication::processEvents();
        std::cout<<"Qt Place Actors / Camera / Lights / Drop: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:21;
    }
    if(parser.isSet(smoke)) {
        QTemporaryDir temporary;
        if(!temporary.isValid())return 3;
        bool ok=window->runSmoke(temporary.path());
        // Flush the actual failure before queued browser status updates can replace it.
        if(!ok)std::cerr<<"Qt editor smoke failed: "<<window->statusBar()->currentMessage().toStdString()<<std::endl;
        QCoreApplication::processEvents();
        std::cout<<"Qt unified editor + scene + asset placement + undo/redo: "
                 <<(ok?"PASS":"FAIL")<<std::endl;
        return ok?0:4;
    }
    startup.complete(startup.warning_count()?"READY_WITH_WARNINGS":"READY");
    return app->exec();
}

static void northstar_qt_log_handler(QtMsgType type,
    QMessageLogContext const& context,QString const& message) {
    using Level=northstarcpp::diagnostics::console::Level;
    Level const level=type==QtDebugMsg?Level::debug:
                      type==QtInfoMsg?Level::info:
                      type==QtWarningMsg?Level::warn:
                      type==QtCriticalMsg?Level::error:
                      type==QtFatalMsg?Level::fatal:Level::info;
    std::string channel="qt";
    if(context.category && *context.category &&
       std::string_view(context.category)!="default") {
        channel+=".";
        channel+=context.category;
    }
    northstarcpp::diagnostics::console::emit_record(
        level,channel,message.toUtf8().toStdString());
}

int main(int argc,char** argv) {
    auto const previousQtLogHandler=qInstallMessageHandler(&northstar_qt_log_handler);
    struct QtLogHandlerReset {
        QtMessageHandler prior;
        ~QtLogHandlerReset(){qInstallMessageHandler(prior);}
    } qtLogHandlerReset{previousQtLogHandler};
    northstarcpp::diagnostics::install_crash_handler();
    northstarcpp::diagnostics::StartupReport startup;
    startup.info("process.begin","host=qt_editor");
    std::unique_ptr<northstarcpp::Logger> logger;
    std::unique_ptr<northstarcpp::diagnostics::console::ScopedSink> nativeLogs;
    try {
        startup.measure("logger.initialize", [&] {
            auto const configuration=northstarcpp::application_logger_configuration(
                "NorthStarCpp-QtEditor");
            if(!configuration.enabled) {
                startup.warning("logger.initialize","logging disabled by bootstrap.json");
                return;
            }
            northstarcpp::prepare_application_log_console(configuration);
            logger=std::make_unique<northstarcpp::Logger>(configuration.options);
            bool const mirror=(configuration.options.sinks&
                NORTHSTAR_LOG_SINK_CONSOLE)==0;
            nativeLogs=std::make_unique<
                northstarcpp::diagnostics::console::ScopedSink>(
                [&logger](auto severity,std::string_view channel,
                          std::string_view message) {
                    using Severity=northstarcpp::diagnostics::console::Level;
                    if(!logger)return;
                    logger->write(
                        severity==Severity::fatal?northstarcpp::LogLevel::fatal:
                        severity==Severity::error?northstarcpp::LogLevel::error:
                        severity==Severity::warn?northstarcpp::LogLevel::warn:
                        severity==Severity::debug?northstarcpp::LogLevel::debug:
                        severity==Severity::trace?northstarcpp::LogLevel::trace:
                                                  northstarcpp::LogLevel::info,
                        channel,message);
                },mirror);
            auto folder=configuration.options.directory;
            if(folder.empty()) {
                if(auto const* local=std::getenv("LOCALAPPDATA"))
                    folder=std::filesystem::u8path(local)/
                        "KaylasSystems"/"NorthStarCpp"/"Logs";
                else folder=std::filesystem::temp_directory_path()/
                    "KaylasSystems"/"NorthStarCpp"/"Logs";
            }
            startup.set_report_path(folder/
                ("NorthStarCpp-QtEditor-"+std::to_string(QCoreApplication::applicationPid())+
                    "-startup.json"));
        });
        if(logger) {
            startup.set_sink([&](auto severity,std::string const& message) {
                using Severity=northstarcpp::diagnostics::StartupReport::Severity;
                logger->write(severity==Severity::error?northstarcpp::LogLevel::error:
                    severity==Severity::warning?northstarcpp::LogLevel::warn:
                        northstarcpp::LogLevel::info,"engine.startup",message);
            });
            startup.info("logger.provider","selected="+logger->provider_name()+
                " version="+logger->provider_version());
        }
    } catch(std::exception const& error) {
        startup.warning("logger.initialize",error.what());
    }
    try {
        auto const exit_code=run_editor(argc,argv,startup,logger.get());
        if(!startup.completed())
            startup.complete(exit_code?"FAILED":
                (startup.warning_count()?"READY_WITH_WARNINGS":"READY"));
        if(logger)logger->flush();
        return exit_code;
    } catch(std::exception const& error) {
        startup.failure("qt.bootstrap",error.what());
        startup.complete("FAILED");
        if(logger) {
            try {logger->flush();}catch(...) {}
        }
        northstarcpp::diagnostics::console::logf(
            "[ERROR] [qt.editor.startup] Qt editor startup failed: %s",
            error.what());
        return 1;
    }
}
