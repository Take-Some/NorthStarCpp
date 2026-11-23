// Cinematic, frameless progress for native Qt map loading.
// Progress represents completed loader stages, not fake asset-byte percentages.
#pragma once
#include "qt_scene_loading_ipc.hpp"
#include "qt_scene_loading_hud.hpp"
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSharedMemory>
#include <QUuid>
#include <QColor>
#include <QPen>
#include <QCursor>
#include <QDialog>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QWindow>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QDebug>
#include <QProgressBar>
#include <QToolButton>
#include <QFrame>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace northstarcpp::editor {

// Lightweight vector spinner: continuous motion while a project/scene is
// loading. Uses a monotonic clock, so delayed Qt frames never accumulate drift.
class QtNorthStarLoadingSpinner final : public QWidget {
public:
    explicit QtNorthStarLoadingSpinner(QWidget* parent=nullptr)
        : QWidget(parent) {
        setObjectName("northstarLoadingSpinner");
        setFixedSize(42,42);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        clock_.start();
        animation_.setInterval(16); // ~60 Hz; no texture or GPU allocations.
        animation_.setTimerType(Qt::PreciseTimer);
        connect(&animation_,&QTimer::timeout,this,[this] {update();});
        animation_.start();
    }

    void setMotionEnabled(bool enabled) {
        if(enabled && !animation_.isActive())animation_.start();
        else if(!enabled && animation_.isActive())animation_.stop();
        update();
    }

    bool isAnimating() const { return animation_.isActive(); }

    qreal rotationDegrees() const {
        return std::fmod(qreal(clock_.elapsed())*0.21,360.0);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width()/2.0,height()/2.0);

        // Soft technical track and a gentle bloom behind the main arc.
        painter.setPen(QPen(QColor(105,162,232,48),2.1,
                            Qt::SolidLine,Qt::RoundCap));
        painter.drawEllipse(QRectF(-14.3,-14.3,28.6,28.6));
        painter.rotate(rotationDegrees());
        painter.setPen(QPen(QColor(65,149,251,35),7.0,
                            Qt::SolidLine,Qt::RoundCap));
        painter.drawArc(QRectF(-14.3,-14.3,28.6,28.6),
                        7*16,120*16);
        painter.setPen(QPen(QColor(65,158,255,115),3.0,
                            Qt::SolidLine,Qt::RoundCap));
        painter.drawArc(QRectF(-14.3,-14.3,28.6,28.6),
                        12*16,150*16);
        painter.setPen(QPen(QColor(184,230,255,245),3.2,
                            Qt::SolidLine,Qt::RoundCap));
        painter.drawArc(QRectF(-14.3,-14.3,28.6,28.6),
                        118*16,44*16);

        // Compact NorthStar diamond remains centered in the moving ring.
        painter.rotate(-rotationDegrees());
        QPainterPath diamond;
        diamond.moveTo(0,-6.5);
        diamond.lineTo(2.0,-1.8);
        diamond.lineTo(6.5,0);
        diamond.lineTo(2.0,1.8);
        diamond.lineTo(0,6.5);
        diamond.lineTo(-2.0,1.8);
        diamond.lineTo(-6.5,0);
        diamond.lineTo(-2.0,-1.8);
        diamond.closeSubpath();
        painter.setPen(QPen(QColor(175,214,255,155),0.9));
        painter.setBrush(QColor(125,191,254,76));
        painter.drawPath(diamond);
    }

private:
    QElapsedTimer clock_;
    QTimer animation_;
};

class QtSceneLoadingDialog final : public QDialog {
public:
    explicit QtSceneLoadingDialog(QString const& scene, QWidget* parent=nullptr)
        : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint) {
        setObjectName("northstarSceneLoadingDialog");
        setWindowTitle("NorthStar Engine | Loading Level");
        setWindowModality(Qt::ApplicationModal);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose,false);
        setFixedSize(860,490);
        scene_name_=scene;
        // This URL resolves to PNG bytes compiled into the Qt Editor executable.
        // No source tree, working directory or runtime PNG is required.
        background_=QPixmap(QStringLiteral(":/northstar/loader.png"));
        if(background_.isNull())
            qWarning("NorthStar loader artwork missing from embedded Qt resources");
        else
            qInfo("NorthStar loader artwork: embedded PNG %dx%d",
                  background_.width(),background_.height());

        // Corporate-cyberpunk HUD, composited above the embedded artwork.
        // Labels retain contrast against both the PNG and gradient fallback.
        setStyleSheet(
            "QLabel { background:transparent; color:#DFE9F7; }"
            "QLabel#levelLoadBrand { color:#B9D9F6; font-size:12px;"
            " font-weight:800; letter-spacing:3px; }"
            "QLabel#levelLoadKicker { color:#6DA7CD; font-size:10px;"
            " font-weight:650; letter-spacing:1.5px; }"
            "QLabel#levelLoadTitle { color:#F5FBFF; font-size:30px;"
            " font-weight:800; letter-spacing:1.1px; }"
            "QLabel#levelLoadScene { color:#B7CBE2; font-size:15px; }"
            "QLabel#levelLoadEyebrow { color:#76BDEC; font-size:10px;"
            " font-weight:700; letter-spacing:2px; }"
            "QLabel#levelLoadPhase { color:#F2F8FF; font-size:15px;"
            " font-weight:700; }"
            "QLabel#levelLoadSubtext { color:#91ABC7; font-size:12px; }"
            "QLabel#levelLoadDuration { color:#6D97B9; font-size:10px; }"
            "QLabel#levelLoadElapsed { color:#A2BDD4; font-size:11px; }"
            "QLabel#levelLoadCounter { color:#A1D8F7; font-size:11px;"
            " font-weight:700; }"
            "QLabel#levelLoadPercent { color:#D6F6FF; font-size:15px;"
            " font-weight:800; }"
            "QLabel#levelLoadSequence { color:#8EB8D8; font-size:10px;"
            " font-weight:700; letter-spacing:1.5px; }"
            "QToolButton#northstarLoadingMotionToggle {"
            " border:1px solid rgba(104,180,243,84); border-radius:4px;"
            " background:rgba(20,44,69,150); color:#B9DDF8;"
            " padding:5px 10px; font-size:10px; font-weight:700; }"
            "QToolButton#northstarLoadingMotionToggle:hover {"
            " background:rgba(33,77,112,200); border-color:#6ABDFB; }"
            "QToolButton#northstarLoadingMotionToggle:focus {"
            " border-color:#B7F1FF; }"
            "QProgressBar#levelLoadProgress { border:1px solid #355C7B;"
            " border-radius:4px; background:rgba(13,32,51,160); height:8px; }"
            "QProgressBar#levelLoadProgress::chunk { border-radius:3px;"
            " background:qlineargradient(x1:0,y1:0,x2:1,y2:0,"
            " stop:0 #307EC3,stop:0.65 #4BBCF8,stop:1 #A4F0FF); }");

        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(48,34,48,38);
        layout->setSpacing(0);

        auto* brandRow=new QHBoxLayout();
        brandRow->setSpacing(14);
        auto* brand=new QLabel("✦  NORTHSTAR ENGINE",this);
        brand->setObjectName("levelLoadBrand");
        brandRow->addWidget(brand);
        registerDragSurface(brand);
        brandRow->addStretch();
        auto* section=new QLabel("BOOT / SYSTEM INITIALIZATION",this);
        section->setObjectName("levelLoadKicker");
        brandRow->addWidget(section);
        registerDragSurface(section);
        motion_toggle_=new QToolButton(this);
        motion_toggle_->setObjectName("northstarLoadingMotionToggle");
        motion_toggle_->setAccessibleName("Toggle loading visual effects");
        motion_toggle_->setToolTip("Disable animated effects without pausing project loading");
        motion_toggle_->setCheckable(true);
        motion_toggle_->setChecked(true);
        motion_toggle_->setText("FX  ON");
        motion_toggle_->setCursor(Qt::PointingHandCursor);
        brandRow->addWidget(motion_toggle_);
        layout->addLayout(brandRow);
        layout->addSpacing(34);

        auto* eyebrow=new QLabel("SYSTEM // WORLD BOOTSTRAP",this);
        eyebrow->setObjectName("levelLoadEyebrow");
        layout->addWidget(eyebrow);
        registerDragSurface(eyebrow);
        layout->addSpacing(7);
        auto* heading=new QLabel("INITIALIZING WORLD",this);
        heading->setObjectName("levelLoadTitle");
        heading->setMaximumWidth(550);
        layout->addWidget(heading);
        registerDragSurface(heading);
        layout->addSpacing(9);
        auto* target=new QLabel(scene,this);
        target->setObjectName("levelLoadScene");
        target->setAccessibleName("Loading project or scene");
        target->setWordWrap(true);
        target->setMaximumWidth(480);
        target->setMaximumHeight(42);
        layout->addWidget(target);
        registerDragSurface(target);
        layout->addStretch(1);

        // Human-readable work state; every message comes from a real
        // project/scene loader stage, not a synthetic animation timeline.
        auto* activity=new QHBoxLayout();
        activity->setSpacing(15);
        activity->setAlignment(Qt::AlignVCenter);
        spinner_=new QtNorthStarLoadingSpinner(this);
        activity->addWidget(spinner_,0,Qt::AlignVCenter);
        auto* activityText=new QVBoxLayout();
        activityText->setSpacing(5);
        phase_=new QLabel("Preparing scene loader...",this);
        phase_->setObjectName("levelLoadPhase");
        phase_->setWordWrap(true);
        phase_->setMaximumWidth(565);
        activityText->addWidget(phase_);
        registerDragSurface(phase_);
        detail_=new QLabel("Waiting for the first actual loading checkpoint",this);
        detail_->setObjectName("levelLoadSubtext");
        detail_->setWordWrap(true);
        detail_->setMaximumWidth(550);
        activityText->addWidget(detail_);
        registerDragSurface(detail_);
        activity->addLayout(activityText,1);
        layout->addLayout(activity);
        layout->addSpacing(15);

        auto* sequenceHeader=new QHBoxLayout();
        auto* sequence=new QLabel("CHECKPOINT MATRIX  /  ACTUAL PROGRESS",this);
        sequence->setObjectName("levelLoadSequence");
        sequenceHeader->addWidget(sequence);
        registerDragSurface(sequence);
        sequenceHeader->addStretch();
        phase_duration_=new QLabel("AWAITING FIRST CHECKPOINT",this);
        phase_duration_->setObjectName("levelLoadDuration");
        sequenceHeader->addWidget(phase_duration_);
        registerDragSurface(phase_duration_);
        layout->addLayout(sequenceHeader);
        layout->addSpacing(4);

        stage_rail_=new loadinghud::StageRail(this);
        stage_rail_->setToolTip(
            "Solid segments are completed loader stages. The pulsing segment "
            "is active; this is not an estimated percentage.");
        layout->addWidget(stage_rail_);
        layout->addSpacing(7);

        progress_=new QProgressBar(this);
        progress_->setObjectName("levelLoadProgress");
        progress_->setAccessibleName("Actual loading progress");
        progress_->setToolTip(
            "Progress is determined by completed startup and scene checkpoints.");
        progress_->setRange(0,8);
        progress_->setValue(0);
        progress_->setTextVisible(false);
        progress_->setFixedHeight(8);
        layout->addWidget(progress_);
        layout->addSpacing(12);

        auto* footer=new QHBoxLayout();
        footer->setSpacing(14);
        counter_=new QLabel("0 / 8 checkpoints completed",this);
        counter_->setObjectName("levelLoadCounter");
        footer->addWidget(counter_);
        registerDragSurface(counter_);
        footer->addStretch(1);
        elapsed_=new QLabel("ELAPSED  0.0 S",this);
        elapsed_->setObjectName("levelLoadElapsed");
        footer->addWidget(elapsed_);
        registerDragSurface(elapsed_);
        percent_=new QLabel("0%",this);
        percent_->setObjectName("levelLoadPercent");
        percent_->setMinimumWidth(50);
        percent_->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        footer->addWidget(percent_);
        registerDragSurface(percent_);
        layout->addLayout(footer);

        connect(motion_toggle_,&QToolButton::toggled,this,[this](bool enabled) {
            motion_enabled_=enabled;
            motion_toggle_->setText(enabled?"FX  ON":"FX  OFF");
            spinner_->setMotionEnabled(enabled);
            stage_rail_->setMotionEnabled(enabled);
            if(enabled)hud_refresh_.start();
            else hud_refresh_.stop();
            update();
        });

        clock_.start();
        connect(&refresh_,&QTimer::timeout,this,[this] {
            elapsed_->setText(
                QString("ELAPSED  %1 S").arg(clock_.elapsed()/1000.0,0,'f',1));
        });
        refresh_.start(100);
        // One lightweight 25 Hz procedural HUD timer; the standalone
        // loading process owns its own Qt event loop when Editor stalls.
        hud_refresh_.setInterval(40);
        connect(&hud_refresh_,&QTimer::timeout,this,[this] {
            update();
            if(stage_rail_)stage_rail_->update();
        });
        hud_refresh_.start();
    }

    ~QtSceneLoadingDialog() override {finishIsolated();}

    // Start an independent GUI process. The editor never needs to pump Qt
    // events to keep the spinner moving. If unavailable, callers display
    // this in-process dialog as a compatibility fallback.
    bool startIsolated() {
        if(isolated_ipc_.isAttached())return true;
        auto const directory=QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
        auto const host=QDir(directory).filePath("northstarcpp_loader.exe");
#else
        auto const host=QDir(directory).filePath("northstarcpp_loader");
#endif
        if(!QFileInfo::exists(host)) {
            qWarning("NorthStar loader host executable unavailable: %s",
                     qPrintable(host));
            return false;
        }
        auto const key="NorthStarLoader_"+QUuid::createUuid().toString(
            QUuid::WithoutBraces);
        isolated_ipc_.setKey(key);
        if(!isolated_ipc_.create(int(sizeof(loadingipc::State)))) {
            qWarning("NorthStar loading IPC create failed: %s",
                     qPrintable(isolated_ipc_.errorString()));
            return false;
        }
        if(!isolated_ipc_.lock()) {
            isolated_ipc_.detach();
            return false;
        }
        auto* state=reinterpret_cast<loadingipc::State*>(isolated_ipc_.data());
        *state=loadingipc::State{};
        state->producer_pid=std::uint32_t(QCoreApplication::applicationPid());
        state->completed=std::uint32_t(progress_->value());
        state->total=std::uint32_t(total_stages_);
        state->scene_offset=std::uint32_t(scene_offset_);
        loadingipc::copyUtf8(state->project,scene_name_);
        loadingipc::copyUtf8(state->phase,current_phase_);
        loadingipc::copyUtf8(state->detail,detail_->text());
        ++state->revision;
        isolated_ipc_.unlock();
        if(!QProcess::startDetached(host,{key},directory)) {
            qWarning("NorthStar loader host failed to start");
            isolated_ipc_.detach();
            return false;
        }
        pump_events_=false;
        qInfo("NorthStar independent loading host started; ipc=%s",
              qPrintable(key));
        return true;
    }

    void finishIsolated() {
        if(!isolated_ipc_.isAttached())return;
        if(isolated_ipc_.lock()) {
            auto* state=reinterpret_cast<loadingipc::State*>(
                isolated_ipc_.data());
            if(state && state->signature==loadingipc::magic) {
                state->stop=1;
                ++state->revision;
            }
            isolated_ipc_.unlock();
        }
        isolated_ipc_.detach();
    }

    // Used by an integration smoke to check the independent GUI loop.
    std::uint32_t isolatedAnimationTicks() {
        if(!isolated_ipc_.isAttached() || !isolated_ipc_.lock())return 0;
        auto const* state=reinterpret_cast<loadingipc::State const*>(
            isolated_ipc_.constData());
        auto const ticks=state?state->animation_ticks:0;
        isolated_ipc_.unlock();
        return ticks;
    }
    std::uint32_t isolatedAcknowledgedRevision() {
        if(!isolated_ipc_.isAttached() || !isolated_ipc_.lock())return 0;
        auto const* state=reinterpret_cast<loadingipc::State const*>(
            isolated_ipc_.constData());
        auto const revision=state?state->acknowledged_revision:0;
        isolated_ipc_.unlock();
        return revision;
    }
    void setSynchronousPaintEnabled(bool enabled) {pump_events_=enabled;}

    // A frameless dialog is centered on the monitor containing the editor.
    // For command-line startup, the cursor monitor is used because the editor
    // has not been shown yet. Avoid centering relative to an invisible parent.
    void centerOnScreen() {
        QScreen* screen=nullptr;
        if(auto* owner=parentWidget();owner && owner->isVisible())
            screen=QGuiApplication::screenAt(
                owner->mapToGlobal(owner->rect().center()));
        if(!screen)screen=QGuiApplication::screenAt(QCursor::pos());
        if(!screen)screen=QGuiApplication::primaryScreen();
        if(!screen)return;
        auto const usable=screen->availableGeometry();
        move(usable.center().x()-width()/2,
             usable.center().y()-height()/2);
    }

    // Reuse the same dialog across process startup and scene initialization.
    // Project startup owns four checkpoints before the eight scene checkpoints.
    // Standalone scene opens retain the original eight-stage behavior.
    void configureStages(int total,int sceneOffset=0) {
        total_stages_=std::max(total,1);
        scene_offset_=std::clamp(sceneOffset,0,total_stages_);
        progress_->setRange(0,total_stages_);
        progress_->setValue(0);
        stage_rail_->setStages(0,total_stages_);
        counter_->setText(QString("0 / %1 checkpoints completed").arg(total_stages_));
        percent_->setText("0%");
        phase_duration_->setText("AWAITING FIRST CHECKPOINT");
        update();
        publishIsolated();
    }

    qint64 advanceScene(int completed,QString const& phase,QString const& detail) {
        return advance(scene_offset_+completed,phase,detail);
    }

    // Returns time spent in the preceding phase (ms).
    qint64 advance(int completed,QString const& phase,QString const& detail) {
        qint64 const now=clock_.elapsed();
        qint64 const previous=now-last_transition_ms_;
        last_transition_ms_=now;
        current_phase_=phase;
        phase_->setText(phase);
        detail_->setText(detail);
        auto const reached=std::clamp(completed,0,total_stages_);
        progress_->setValue(reached);
        stage_rail_->setStages(reached,total_stages_);
        counter_->setText(QString("%1 / %2 checkpoints completed")
                              .arg(reached).arg(total_stages_));
        percent_->setText(QString::number(
            qRound(100.0*reached/total_stages_))+"%");
        phase_duration_->setText(previous>0?
            QString("PREVIOUS STAGE  %1 S").arg(previous/1000.0,0,'f',2):
            QString("AWAITING FIRST CHECKPOINT"));
        // Publish before the editor enters any CPU/GPU blocking operation.
        // The independent host keeps animating even if this thread stalls.
        publishIsolated();
        if(pump_events_)
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        return previous;
    }

    qint64 elapsedMs() const {return clock_.elapsed();}
    QString currentPhase() const {return current_phase_;}

protected:
    // One-time placement is important: re-showing a dialog after a manual move
    // must not snap it back to the screen center.
    void showEvent(QShowEvent* event) override {
        QDialog::showEvent(event);
        if(!initial_position_set_) {
            initial_position_set_=true;
            centerOnScreen();
        }
    }

    // QLabel normally consumes mouse input, so title/status labels are
    // explicitly registered as drag surfaces along with the panel itself.
    bool eventFilter(QObject* watched,QEvent* event) override {
        if(watched && watched->property("northstarLoaderDragSurface").toBool()) {
            switch(event->type()) {
            case QEvent::MouseButtonPress:
                if(beginDrag(static_cast<QMouseEvent*>(event)))return true;
                break;
            case QEvent::MouseMove:
                if(moveDrag(static_cast<QMouseEvent*>(event)))return true;
                break;
            case QEvent::MouseButtonRelease:
                if(endDrag(static_cast<QMouseEvent*>(event)))return true;
                break;
            default:break;
            }
        }
        return QDialog::eventFilter(watched,event);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if(!beginDrag(event))QDialog::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if(!moveDrag(event))QDialog::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if(!endDrag(event))QDialog::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        auto const panel=QRectF(5,5,width()-10,height()-10);
        QPainterPath silhouette;
        silhouette.addRoundedRect(panel,13,13);
        painter.save();
        painter.setClipPath(silhouette);

        // Original artwork and branded star are stored in the executable.
        if(!background_.isNull()) {
            painter.drawPixmap(panel,background_,QRectF(background_.rect()));
        }else {
            QLinearGradient fallback(panel.topLeft(),panel.bottomRight());
            fallback.setColorAt(0,QColor("#172638"));
            fallback.setColorAt(1,QColor("#08121F"));
            painter.fillRect(panel,fallback);
        }

        // Keep loader status readable without covering the right-hand logo.
        QLinearGradient legibility(
            QPointF(panel.left(),panel.top()),
            QPointF(panel.left()+width()*0.57,panel.top()));
        legibility.setColorAt(0,QColor(1,9,20,135));
        legibility.setColorAt(0.65,QColor(1,9,20,68));
        legibility.setColorAt(1,QColor(1,9,20,0));
        painter.fillRect(panel,legibility);
        loadinghud::paintBackdrop(painter,panel,clock_.elapsed(),
                                  progress_->value(),total_stages_,motion_enabled_);
        painter.restore();
        painter.setPen(QPen(QColor(118,167,223,104),1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(silhouette);
    }

private:
    void registerDragSurface(QWidget* surface) {
        surface->setProperty("northstarLoaderDragSurface",true);
        surface->setToolTip("Drag to move the loading window");
        surface->setCursor(Qt::OpenHandCursor);
        surface->installEventFilter(this);
    }

    bool beginDrag(QMouseEvent* event) {
        if(event->button()!=Qt::LeftButton)return false;
        drag_origin_cursor_=event->globalPosition().toPoint();
        drag_origin_window_=pos();
        fallback_drag_active_=true;

        // Let the window manager handle snapping, DPI and multiple monitors
        // when native movement is available. Offscreen/headless QA uses the
        // deterministic manual fallback instead.
        if(QGuiApplication::platformName()!=QStringLiteral("offscreen")) {
            if(auto* handle=windowHandle();handle && handle->startSystemMove())
                fallback_drag_active_=false;
        }
        event->accept();
        return true;
    }

    bool moveDrag(QMouseEvent* event) {
        if(!fallback_drag_active_)return false;
        if(!(event->buttons()&Qt::LeftButton)) {
            fallback_drag_active_=false;
            return false;
        }
        auto destination=drag_origin_window_+
            (event->globalPosition().toPoint()-drag_origin_cursor_);
        // Keep the header reachable even if a monitor disappears during a
        // drag. Screen coordinates and positions are Qt logical pixels.
        auto* screen=QGuiApplication::screenAt(
            event->globalPosition().toPoint());
        if(!screen)screen=QGuiApplication::screenAt(
            drag_origin_window_+QPoint(width()/2,height()/2));
        if(!screen)screen=QGuiApplication::primaryScreen();
        if(screen) {
            auto const bounds=screen->availableGeometry();
            destination.setX(std::clamp(destination.x(),
                bounds.left()-width()+80,bounds.right()-80));
            destination.setY(std::clamp(destination.y(),
                bounds.top(),bounds.bottom()-60));
        }
        move(destination);
        event->accept();
        return true;
    }

    bool endDrag(QMouseEvent* event) {
        if(event->button()!=Qt::LeftButton || !fallback_drag_active_)
            return false;
        fallback_drag_active_=false;
        event->accept();
        return true;
    }

    void publishIsolated() {
        if(!isolated_ipc_.isAttached() || !isolated_ipc_.lock())return;
        auto* state=reinterpret_cast<loadingipc::State*>(
            isolated_ipc_.data());
        if(state && state->signature==loadingipc::magic) {
            state->completed=std::uint32_t(progress_->value());
            state->total=std::uint32_t(total_stages_);
            state->scene_offset=std::uint32_t(scene_offset_);
            loadingipc::copyUtf8(state->phase,current_phase_);
            loadingipc::copyUtf8(state->detail,detail_->text());
            ++state->revision;
        }
        isolated_ipc_.unlock();
    }

    QSharedMemory isolated_ipc_;
    QString scene_name_;
    bool pump_events_=true;
    bool initial_position_set_=false;
    bool fallback_drag_active_=false;
    QPoint drag_origin_cursor_;
    QPoint drag_origin_window_;
    QPixmap background_;
    QtNorthStarLoadingSpinner* spinner_{};
    QLabel* phase_{};
    QLabel* detail_{};
    QLabel* elapsed_{};
    QLabel* counter_{};
    QProgressBar* progress_{};
    QElapsedTimer clock_;
    QTimer refresh_;
    QTimer hud_refresh_;
    loadinghud::StageRail* stage_rail_{};
    QToolButton* motion_toggle_{};
    QLabel* percent_{};
    QLabel* phase_duration_{};
    bool motion_enabled_=true;
    qint64 last_transition_ms_=0;
    int total_stages_=8;
    int scene_offset_=0;
    QString current_phase_="Preparing";
};

} // namespace northstarcpp::editor
