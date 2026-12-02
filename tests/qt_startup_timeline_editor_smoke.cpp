// Qt Startup Timeline GUI acceptance. No mock JSON editor: exercise real widgets
// and verify that the Player parser reads the saved project override.
#include "../engine/northstarcpp/modules/editor/qt_startup_timeline_editor.hpp"
#include "../engine/northstarcpp/modules/editor/window_startup_logos.hpp"
#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QDialog>
#include <QComboBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QByteArray>
#include <QFile>
#include <QJsonDocument>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#ifdef _WIN32
#include <windows.h>
#endif
#include <QLabel>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace northstarcpp::editor;
namespace fs=std::filesystem;
static void require(bool good,char const* reason) {
    if(!good)throw std::runtime_error(reason);
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    try {
        require(argc>=2,"Missing sharedAssets path");
        QTemporaryDir temp("northstar-startup-editor-XXXXXX");
        require(temp.isValid(),"Cannot create scratch project root");
        fs::path project=fs::u8path(temp.path().toUtf8().toStdString());
        auto registry=std::make_shared<northstarcpp::api::EngineApiRegistry>();
        QtStartupTimelineEditor editor(nullptr,project,fs::u8path(argv[1]),registry);
        auto commands=registry->resolve<northstarcpp::editor::IEditorStartupTimelineCommandsApi>(
            "engine.editor.startup-timeline",northstarcpp::api::ApiContext::editor);
        require(bool(commands),"Startup Commands API not published in host registry");
        require(commands->revision()>0,"Startup Command API revision missing");
        require(editor.logoCount()==1,"GUI failed to load actual Player logos.json");
        require(editor.findChild<QWidget*>("startupTimelineCanvas")!=nullptr,
                "Timeline waveform/keyframes canvas not constructed");
        auto logos=editor.findChild<QTableWidget*>("startupLogoTracks");
        auto keys=editor.findChild<QTableWidget*>("startupKeyframes");
        auto audio=editor.findChild<QTableWidget*>("startupAudioTracks");
        require(logos&&keys&&audio,"Missing editable image/key/audio tracks");
        require(audio->rowCount()==1,"Original logo.mp3 NAC track missing");
        // Real mouse input on the lane, not just calling retime API:
        // one drag results in ONE revisioned Commands API checkpoint.
        editor.show();app.processEvents();
        auto* canvas=editor.findChild<QWidget*>("startupTimelineCanvas");
        require(canvas && canvas->width()>400,"Timeline canvas layout unavailable");
        constexpr int worldTotal=12300,cy=69;
        auto keyX=[&](int ms){
            return 156+int(double(canvas->width()-178)*ms/worldTotal);
        };
        QMouseEvent press(QEvent::MouseButtonPress,
            QPointF(keyX(560),cy),QPointF(keyX(560),cy),
            QPointF(keyX(560),cy),Qt::LeftButton,Qt::LeftButton,
            Qt::NoModifier);
        const auto revisionBeforeDrag=editor.commandRevision();
        QApplication::sendEvent(canvas,&press);
        QMouseEvent move(QEvent::MouseMove,
            QPointF(keyX(900),cy),QPointF(keyX(900),cy),
            QPointF(keyX(900),cy),Qt::NoButton,Qt::LeftButton,
            Qt::NoModifier);
        QApplication::sendEvent(canvas,&move);
        require(editor.commandRevision()==revisionBeforeDrag,
                "Drag wrote checkpoints before mouse release");
        QMouseEvent release(QEvent::MouseButtonRelease,
            QPointF(keyX(900),cy),QPointF(keyX(900),cy),
            QPointF(keyX(900),cy),Qt::LeftButton,Qt::NoButton,
            Qt::NoModifier);
        QApplication::sendEvent(canvas,&release);
        require(editor.commandRevision()==revisionBeforeDrag+1,
                "A single mouse drag must produce exactly one command");
        require(editor.document().value("logos").toArray()[0]
                .toObject().value("keyframes").toArray()[1]
                .toObject().value("time_ms").toInt()==900,
                "Mouse drag did not move first logo keyframe to snapped time");
        require(editor.undoDocument(),"Mouse-drag undo failed");
        require(editor.document().value("logos").toArray()[0]
                .toObject().value("keyframes").toArray()[1]
                .toObject().value("time_ms").toInt()==560,
                "Mouse drag Undo failed to restore original keyframe");
        require(editor.redoDocument(),"Mouse-drag Redo failed");

        auto add=editor.findChild<QPushButton*>("startupAddLogo");
        require(bool(add),"Add Logo toolbar action missing");
        add->click();
        require(editor.logoCount()==2,"The generic editor must still support added clips");
        logos->item(1,0)->setText("TEST CUSTOM LOGO");
        require(editor.document().value("logos").toArray()[1]
                .toObject().value("name").toString()=="TEST CUSTOM LOGO",
                "Edited custom title did not reach JSON model");
        require(editor.validateDocument(),
                "One newly appended clip should preserve valid timeline");
        editor.seek(12100);
        editor.findChild<QPushButton*>("startupAddKeyframe")->click();
        require(editor.validateDocument(),
                "Keyframe authoring produced invalid Player timing");
        editor.findChild<QPushButton*>("startupAddClipAudio")->click();
        require(editor.validateDocument(),
                "Clip-local audio event generated invalid JSON");
        // Typed document Command API: one undo/redo checkpoint per edit,
        // revision conflicts rejected, without touching the saved scene.
        require(editor.commandRevision()>1,"Timeline command API uninitialized");
        auto edited_count=editor.logoCount();
        require(editor.undoDocument(),"Undo audio track command failed");
        require(editor.document().value("logos").toArray().size()==edited_count,
                "Undo audio edit must preserve logo count");
        require(editor.redoDocument(),"Redo audio track command failed");
        require(editor.validateDocument(),"Undo/Redo broke Player JSON");
        // Content Browser emits precisely these VFS references.
        require(editor.dropAssetReference("boot/boot.ytd@bootimg",1),
                "YTD Content Browser drop failed");
        require(editor.document().value("logos").toArray()[1].toObject()
                .value("path").toString()=="boot/boot.ytd@bootimg",
                "YTD drop did not assign image to selected logo");
        require(editor.dropAssetReference("boot/logo.nac",1),
                "NAC Content Browser drop failed");
        auto selectedTrack=editor.document().value("logos").toArray()[1]
            .toObject().value("audio_cues").toArray().last().toObject()
            .value("track_id").toDouble();
        require(selectedTrack==3942835354.0,
                "NAC drag did not use the container's real track ID");
        require(editor.dropAssetReference(
                "boot/logo.nac@track-3942835354",1),
                "Content Browser NAC child reference with @track-ID was rejected");
        require(!editor.dropAssetReference(
                "boot/logo.nac@track-456",1),
                "Nonexistent NAC track ID was incorrectly accepted");
        {
            QMimeData mime;
            mime.setData("application/x-northstar-asset-reference",
                         "boot/boot.ytd@bootimg");
            auto* target=logos->viewport();
            // Exact Content Browser MIME contract, through QWidget eventFilter.
            QDragEnterEvent enter(QPoint(10,10),Qt::CopyAction,&mime,
                                  Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(target,&enter);
            require(enter.isAccepted(),"Content Browser MIME drag not accepted");
            QDropEvent drop(QPointF(10,10),Qt::CopyAction,&mime,
                            Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(target,&drop);
            require(drop.isAccepted(),"Content Browser MIME drop not applied");
        }
        const auto observed=commands->revision();
        require(observed==editor.commandRevision(),
                "Published command revision diverged from editor instance");
        bool rejected=false;
        try {commands->undo(observed-1);}
        catch(std::exception const&){rejected=true;}
        require(rejected,"Stale Commands API revision was erroneously accepted");
        require(!editor.dropAssetReference("../../private/logo.nac",1),
                "Path traversal was accepted from Content Browser");
        require(!editor.dropAssetReference("C:/private/company.ytd@logo",1),
                "Absolute foreign filesystem path was accepted");
        require(editor.undoDocument(),"Undo of NAC drop failed");
        require(editor.redoDocument(),"Redo of NAC drop failed");
        editor.setSnapMs(50);
        auto before=editor.document().value("logos").toArray()[0]
            .toObject().value("keyframes").toArray()[1]
            .toObject().value("time_ms").toInt();
        require(editor.moveKeyframe(0,1,1013,true),
                "Snapped keyframe dragging failed");
        const int snapped=editor.document().value("logos").toArray()[0]
            .toObject().value("keyframes").toArray()[1]
            .toObject().value("time_ms").toInt();
        require(snapped==1000 && snapped!=before,
                "50ms keyframe snap did not round to nearest grid");
        require(editor.undoDocument(),"Undo keyframe drag failed");
        require(editor.document().value("logos").toArray()[0]
                .toObject().value("keyframes").toArray()[1]
                .toObject().value("time_ms").toInt()==before,
                "Undo did not restore original keyframe time");
        require(editor.redoDocument(),"Redo keyframe drag failed");
        require(editor.validateDocument(),
                "Drag-and-drop/Undo/Redo changed valid Player timeline");
        require(editor.saveFile(),"Project Startup Timeline save failed");
        auto path=project/"assets/ui/startup/logos.json";
        require(fs::is_regular_file(path),"Project override JSON not created");
        QFile file(QString::fromUtf8(path.u8string().c_str()));
        require(file.open(QIODevice::ReadOnly),"Project JSON cannot be read");
        auto bytes=file.readAll();
        auto model=northstarcpp::startup_logos::parse_json(
            std::string(bytes.constData(),std::size_t(bytes.size())));
        require(model.cards.size()==2,
                "Saved JSON did not contain GUI-added second logo");
        require(model.audio_cues.size()==4,
                "Saved JSON lost one or more dropped NAC dictionary tracks");
        require(model.cards[1].name=="TEST CUSTOM LOGO",
                "Saved JSON lost edited technology title");
        auto reparsed=QJsonDocument::fromJson(bytes).object();
        require(reparsed.contains("logos") && !reparsed.contains("cards"),
                "Wrong Player startup JSON schema exported");
        QtStartupTimelineEditor reopened(nullptr,project,fs::u8path(argv[1]));
        require(reopened.logoCount()==2 && reopened.validateDocument(),
                "Reloading atomic JSON roundtrip failed");
        const auto saved=reopened.document();
        require(reopened.undoDocument(),"Persistent Undo missing after reopen");
        require(reopened.document()!=saved,"Persistent Undo did not change document");
        require(reopened.redoDocument() && reopened.document()==saved,
                "Persistent Redo did not restore saved document");

        {
            QWidget editorShell;
            openStartupTimelineEditor(&editorShell,project,fs::u8path(argv[1]),
                                      registry);
            auto* modeless=dynamic_cast<QtStartupTimelineEditor*>(
                editorShell.findChild<QWidget*>("startupTimelineEditor"));
            require(modeless && !modeless->isModal(),
                "Startup Timeline blocks Content Browser drag via modal exec");
            openStartupTimelineEditor(&editorShell,project,fs::u8path(argv[1]),
                                      registry);
            require(editorShell.findChildren<QWidget*>(
                "startupTimelineEditor").size()==1,
                "Opening the same project duplicates a live Startup Timeline window");
            modeless->close();app.processEvents();
        }

        if(argc>=3 && (std::string(argv[2])=="--gpu" ||
                       std::string(argv[2])=="--gpu-d3d12")) {
            const bool direct3d=std::string(argv[2])=="--gpu-d3d12";
            QString const provider=direct3d?"d3d12":"vulkan";
            if(direct3d) {
                auto* selector=reopened.findChild<QComboBox*>("startupPreviewProvider");
                require(bool(selector),"GPU picker missing");
                selector->setCurrentIndex(1);
            }
            // Actual HWND swapchain owned by the current Vulkan provider.
            reopened.show();app.processEvents();
            auto* start=reopened.findChild<QPushButton*>("startupActivateGpu");
            auto* gpuStatus=reopened.findChild<QLabel*>("startupGpuStatus");
            require(start&&gpuStatus,"Qt GPU preview controls missing");
            start->click();app.processEvents();
            require(gpuStatus->text().contains(provider,Qt::CaseInsensitive),
                    "Startup GPU preview did not initialize Vulkan");
            for(int ms:{560,1940,7950,11000}) {
                reopened.seek(ms);app.processEvents();
            }
            require(gpuStatus->text().contains(provider,Qt::CaseInsensitive),
                    "Vulkan GPU preview unavailable after scrubbing");
            // Direct GPU framebuffer readback: QWidget::grab() normally
            // does not include the pixels in a native Vulkan child HWND.
            reopened.seek(1940);app.processEvents();
            auto pixels=reopened.captureGpuPreview();
            if(pixels.isNull()||pixels.width()<=400||pixels.height()<=90){
                auto* info=reopened.findChild<QLabel*>("startupTimelineStatus");
                throw std::runtime_error(std::string("Vulkan editor GPU capture failed: ")+
                    (info?info->text().toStdString():std::string("no status")));
            }
            std::size_t visible=0;
            for(int y=0;y<pixels.height();y+=2)
                for(int x=0;x<pixels.width();x+=2) {
                    auto rgb=pixels.pixelColor(x,y);
                    if(rgb.red()>90&&rgb.green()>95&&rgb.blue()>105)++visible;
                }
            auto gpuCapture=fs::current_path()/"startup_timeline_native_vulkan.png";
            require(pixels.save(QString::fromUtf8(gpuCapture.u8string().c_str())),
                    "Could not save actual Vulkan framebuffer");
            std::cerr<<"GPU capture "<<pixels.width()<<"x"<<pixels.height()
                     <<" bright_grid_pixels="<<visible<<"\n";
            require(visible>50,"Qt Vulkan GPU preview appears to be black");
            // Capture the Qt document UI (native HWND can be omitted by Qt grab).
            fs::path capture=fs::current_path()/"startup_timeline_editor_vulkan.png";
            require(reopened.grab().save(QString::fromUtf8(
                capture.u8string().c_str())),"Cannot save Qt GPU editor capture");
            // Sound track authoring must also exercise the actual engine.audio
            // path (unlike a waveform-only fake).
            auto* play=reopened.findChild<QPushButton*>("startupPlay");
            auto* stop=reopened.findChild<QPushButton*>("startupStop");
            auto* timelineStatus=reopened.findChild<QLabel*>("startupTimelineStatus");
            require(play&&stop&&timelineStatus,"Audio audition controls missing");
            reopened.seek(1940);
            play->click();
            QElapsedTimer clock;clock.start();
            while(clock.elapsed()<180) {
                app.processEvents();
                Sleep(10);
            }
            require(reopened.playheadMs()>1990,
                    "Native playback did not resume at selected NAC time");
            require(!timelineStatus->text().contains("NAC preview stopped") &&
                    !timelineStatus->text().contains("Cannot audition"),
                    "Native NAC audition failed");
            stop->click();
            auto* cinemaButton=reopened.findChild<QPushButton*>("startupCinema");
            require(cinemaButton,"Cinematic GPU preview action missing");
            cinemaButton->click();app.processEvents();
            auto* cinema=reopened.findChild<QDialog*>("startupCinematicWindow");
            require(cinema && cinema->isVisible() &&
                    cinema->width()>=900 && cinema->height()>=550,
                    "Separate cinematic window did not open");
            auto* cinemaSurface=cinema->findChild<QWidget*>(
                "startupCinematicGpuSurface");
            require(cinemaSurface && cinemaSurface->winId()!=0,
                    "Cinematic window has no native GPU HWND");
            require(timelineStatus->text().contains("Cinematic GPU preview") &&
                    timelineStatus->text().contains(provider,Qt::CaseInsensitive),
                    "Cinematic viewport did not initialize real Vulkan");
            reopened.seek(7950);app.processEvents();
            cinema->close();app.processEvents();
            if(argc>=5) {
                // Optional HD export of the unmodified engine timeline.
                if(argc>=6 && std::string(argv[5])=="--original-hd") {
                    fs::create_directories(project/"original"/"assets");
                    QtStartupTimelineEditor original(nullptr,project/"original",
                                                     fs::u8path(argv[1]));
                    original.show();app.processEvents();
                    auto* selector=original.findChild<QComboBox*>("startupPreviewProvider");
                    selector->setCurrentIndex(direct3d?1:0);
                    if(!original.exportVideo(QString::fromUtf8(argv[4]),
                        QString::fromUtf8(argv[3]),1280,720,30))
                        throw std::runtime_error(original.findChild<QLabel*>(
                            "startupTimelineStatus")->text().toStdString());
                } else {
                    require(reopened.exportVideo(QString::fromUtf8(argv[4]),
                        QString::fromUtf8(argv[3]),320,180,24),
                        "Native GPU MP4 export failed");
                }
                QFile output(QString::fromUtf8(argv[4]));
                require(output.open(QIODevice::ReadOnly)&&output.size()>10000,
                        "Missing encoded video");
                std::cout<<"MP4 export PASS "<<argv[4]<<" bytes="<<output.size()<<"\n";
            }
            std::cout<<"Qt Startup Preview PASS provider="<<provider.toStdString()<<": native HWND,"
                        " soundtrack-keyframed single-shot scrub\n";
            reopened.hide();
        }

        std::cout<<"Qt Startup Timeline PASS: editor UI, logo array, wave, "
                   "keyframe, local NAC cue, atomic save, Player parse, reload\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"Qt Startup Timeline FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
