// NorthStar Startup Timeline — native Qt editor + real engine.ui Vulkan/D3D12 preview.
// Preserve project JSON and use the exact Player parser before committing edits.
#include "qt_startup_timeline_editor.hpp"
#include "window_startup_logos.hpp"
#include "window_startup_audio.hpp"
#include "../viewport/viewport.hpp"
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QKeySequence>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QScrollBar>
#include <QGroupBox>
#include <QFrame>
#include <QDir>
#include <QCloseEvent>
#include <cmath>
#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>

namespace northstarcpp::editor {
namespace fs=std::filesystem;
using startup_logos::Config;
using startup_logos::Clock;

static QString qstring(fs::path const& p) {
    auto u=p.u8string();return QString::fromUtf8(u.data(),int(u.size()));
}
static fs::path pathFrom(QString const& s) {
    auto const utf8=s.toUtf8();
    return fs::u8path(std::string(utf8.data(),std::size_t(utf8.size())));
}
static std::string bytes(QByteArray const& b) {
    return {b.constData(),std::size_t(b.size())};
}
static QTableWidget* table(QWidget* parent,QStringList columns,char const* id) {
    auto* t=new QTableWidget(0,columns.size(),parent);
    t->setObjectName(id);
    t->setHorizontalHeaderLabels(columns);
    t->setAlternatingRowColors(true);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    t->verticalHeader()->setDefaultSectionSize(24);
    return t;
}
static QTableWidgetItem* cell(QString const& value) {
    return new QTableWidgetItem(value);
}
static QString string(QJsonObject const& obj,char const* key) {
    return obj.value(QLatin1String(key)).toString();
}
static int integer(QJsonObject const& obj,char const* key,int fallback=0) {
    return obj.value(QLatin1String(key)).toInt(fallback);
}
static double floating(QJsonObject const& obj,char const* key,double fallback=0) {
    return obj.value(QLatin1String(key)).toDouble(fallback);
}
static QString cellText(QTableWidget* t,int row,int col) {
    auto* i=t->item(row,col);
    return i?i->text().trimmed():QString{};
}
static int integerText(QString const& text,int fallback=0) {
    if(text.isEmpty() || text=="auto")return fallback;
    bool ok=false;const int value=text.toInt(&ok);
    if(!ok)throw std::invalid_argument("Expected an integer timeline value");
    return value;
}
static double realText(QString const& text,double fallback=0.) {
    if(text.isEmpty())return fallback;
    bool ok=false;const double value=text.toDouble(&ok);
    if(!ok || !std::isfinite(value))
        throw std::invalid_argument("Expected a finite animation value");
    return value;
}

// Interactive canvas: ruler, per-logo lanes, keyframe markers, wave RMS lane,
// and a moving playhead. Input selection/scrubbing is coordinated by the Qt host.
class StartupTimelineCanvas final:public QWidget {
public:
    explicit StartupTimelineCanvas(QWidget* parent):QWidget(parent) {
        setObjectName("startupTimelineCanvas");
        setMinimumHeight(250);
        setMouseTracking(true);
    }
    void setData(Config value,QVector<int> wave,int step,int selected) {
        config_=std::move(value);
        levels_=std::move(wave);
        step_=step;selected_=selected;
        setMinimumHeight(125+int(config_.cards.size())*34);
        update();
    }
    void setPlayhead(int ms) {playhead_=ms;update();}
    void setSelection(int selected){selected_=selected;update();}
    std::function<void(int)> onScrub;
    std::function<void(int)> onSelect;
    std::function<void(int)> onAddKeyframe;
    std::function<void(int,int,int,bool)> onMoveKeyframe;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#0d1420"));
        constexpr int left=156,top=40,rowHeight=34;
        const auto total=std::max<std::uint32_t>(1000,
            config_.cards.empty()?1000:
                config_.cards.back().start_ms+
                config_.cards.back().duration_ms);
        const double scale=double(std::max(1,width()-left-22))/total;
        auto x=[&](std::uint32_t t){return left+int(scale*t);};
        p.setPen(QColor("#aebdd0"));
        p.drawText(12,25,"STARTUP / TRACKS");
        const auto ticks=std::min(40,std::max(1,int(total/1000)));
        for(int i=0;i<=ticks;++i) {
            int t=int((std::uint64_t(total)*i)/ticks);
            int px=x(std::uint32_t(t));
            p.setPen(QColor("#283849"));
            p.drawLine(px,top-10,px,height()-12);
            p.setPen(QColor("#8a9bac"));
            p.drawText(px+3,22,QString::number(double(t)/1000.,'f',1)+"s");
        }
        for(int i=0;i<int(config_.cards.size());++i) {
            auto const& c=config_.cards[std::size_t(i)];
            int y=top+i*rowHeight;
            p.fillRect(QRect(0,y,width(),rowHeight-1),
                QColor(i==selected_?"#203447":"#152231"));
            p.setPen(i==selected_?QColor("#d9e9f9"):QColor("#a9bed1"));
            p.drawText(QRect(9,y,140,rowHeight),Qt::AlignVCenter,
                QString("#%1 %2").arg(i+1).arg(
                    QString::fromStdString(c.name).left(17)));
            QRect bar(x(c.start_ms)+1,y+4,
                std::max(3,x(c.start_ms+c.duration_ms)-x(c.start_ms)-2),22);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(c.effect=="audio_ripple"?"#367ea3":"#4a648e"));
            p.drawRoundedRect(bar,4,4);
            if(c.transition=="crossfade") {
                QRect fade(x(c.start_ms),y+4,
                    std::max(2,x(c.start_ms+c.transition_ms)-x(c.start_ms)),22);
                p.setBrush(QColor("#69c5c8"));
                p.drawRect(fade);
            }
            p.setPen(QColor("#ecf5ff"));
            p.drawText(bar.adjusted(8,0,-3,0),Qt::AlignVCenter,
                QString::fromStdString(c.effect));
            for(auto const& key:c.keyframes) {
                const int xx=x(c.start_ms+key.time_ms);
                const int cy=y+29;
                QPolygon diamond{{xx,cy-5},{xx+5,cy},{xx,cy+5},{xx-5,cy}};
                p.setBrush(QColor("#ffd58c"));p.setPen(Qt::NoPen);
                p.drawPolygon(diamond);
            }
        }
        const int waveY=top+int(config_.cards.size())*rowHeight+18;
        p.fillRect(QRect(0,waveY-17,width(),82),QColor("#152633"));
        p.setPen(QColor("#b8d8e3"));
        p.drawText(12,waveY+6,"AUDIO / RMS");
        p.setPen(QColor("#60b8d3"));
        if(!levels_.empty() && step_>0) {
            QPolygonF line;
            line.reserve(levels_.size());
            for(int i=0;i<levels_.size();++i)
                line<<QPointF(x(std::uint32_t(i*step_)),
                             waveY+20-(levels_[i]/255.)*29);
            p.drawPolyline(line);
        }
        for(auto const& cue:config_.audio_cues) {
            int px=x(cue.at_ms);
            p.setPen(QColor("#ecb96c"));
            p.drawLine(px,waveY-10,px,waveY+29);
            p.drawText(px+3,waveY-3,
                QString("NAC %1").arg(cue.track_id));
        }
        p.setPen(QPen(QColor("#f7d690"),2));
        int const px=x(std::uint32_t(std::max(0,playhead_)));
        p.drawLine(px,top-23,px,height()-10);
        p.setBrush(QColor("#f7d690"));p.drawEllipse(QPoint(px,top-23),4,4);
    }
    void mousePressEvent(QMouseEvent* event) override {
        constexpr int top=40,rowHeight=34;
        int r=(event->pos().y()-top)/rowHeight;
        dragging_key_=-1;dragging_logo_=-1;
        if(event->pos().y()>=top &&
            r>=0&&r<int(config_.cards.size())) {
            if(onSelect)onSelect(r);
            auto const& clip=config_.cards[std::size_t(r)];
            auto total=config_.cards.empty()?1000u:
                config_.cards.back().start_ms+config_.cards.back().duration_ms;
            auto screen=[&](unsigned ms){
                return 156+int(double(std::max(1,width()-178))*ms/
                    std::max(1u,total));
            };
            const int cy=top+r*rowHeight+29;
            if(std::abs(event->pos().y()-cy)<=9){
                for(int k=0;k<int(clip.keyframes.size());++k)
                    if(std::abs(event->pos().x()-
                        screen(clip.start_ms+clip.keyframes[std::size_t(k)].time_ms))<=8){
                        dragging_key_=k;dragging_logo_=r;break;
                    }
            }
        }
        if(dragging_key_<0)scrub(event->pos().x());
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if(!event->buttons().testFlag(Qt::LeftButton))return;
        if(dragging_key_>=0&&onMoveKeyframe) {
            onMoveKeyframe(dragging_logo_,dragging_key_,at(event->pos().x()),false);
        }else scrub(event->pos().x());
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if(dragging_key_>=0 && onMoveKeyframe)
            onMoveKeyframe(dragging_logo_,dragging_key_,at(event->pos().x()),true);
        dragging_key_=-1;dragging_logo_=-1;
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        constexpr int top=40,rowHeight=34;
        const int row=(event->pos().y()-top)/rowHeight;
        if(row>=0 && row<int(config_.cards.size())) {
            if(onSelect)onSelect(row);
            if(onAddKeyframe)onAddKeyframe(at(event->pos().x()));
        }
    }
private:
    int at(int px) const {
        auto total=config_.cards.empty()?1000u:
            config_.cards.back().start_ms+config_.cards.back().duration_ms;
        return std::clamp(int((px-156)*double(total)/
            std::max(1,width()-178)),0,int(total));
    }
    void scrub(int px){if(onScrub)onScrub(at(px));}
    Config config_{};
    QVector<int> levels_;
    int step_=20,selected_=0,playhead_=0;
    int dragging_key_=-1,dragging_logo_=-1;
};

QtStartupTimelineEditor::QtStartupTimelineEditor(
    QWidget* parent,fs::path project_root,fs::path shared_assets,
    std::shared_ptr<api::EngineApiRegistry> registry):
    QDialog(parent),project_root_(std::move(project_root)),
    shared_root_(std::move(shared_assets)),registry_(std::move(registry)) {
    setObjectName("startupTimelineEditor");
    setWindowTitle("NorthStar — Startup Timeline Sequencer");
    setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
    resize(1400,1000);
    file_=project_root_/"assets/ui/startup/logos.json";
    command_history_=std::make_shared<StartupTimelineCommandHistory>();
    if(registry_)
        command_api_lease_=registry_->publishOwned<IEditorStartupTimelineCommandsApi>(
            {"engine.editor.startup-timeline","northstar.editor",1,0,
             api::ApiContext::editor},command_history_,true);
    buildUi();
    auto fallback=shared_root_/"ui/startup/logos.json";
    try {
        if(fs::is_regular_file(file_))loadFile(file_);
        else if(fs::is_regular_file(fallback)) {
            loadFile(fallback);
            file_=project_root_/"assets/ui/startup/logos.json";
            source_digest_.clear(); // new project override; never mutate sharedAssets
            dirty_=true;
            setStatus("Project has no override. Save creates assets/ui/startup/logos.json");
        } else {
            auto cfg=startup_logos::defaults();
            QJsonObject doc{{"version",1},{"enabled",true},{"skippable",true}};
            QJsonArray logos;
            for(auto const& c:cfg.cards)
                logos.append(QJsonObject{{"name",QString::fromStdString(c.name)},
                    {"path",QString::fromStdString(c.image)},
                    {"duration_ms",int(c.duration_ms)},
                    {"effect",QString::fromStdString(c.effect)}});
            doc.insert("logos",logos);
            doc.insert("background_image",QString::fromStdString(cfg.background_image));
            doc.insert("shader_hlsl",QString::fromStdString(cfg.shader_hlsl));
            doc.insert("shader_spirv",QString::fromStdString(cfg.shader_spirv));
            setDocument(doc);
        }
    }catch(std::exception const& e) {
        setStatus(QString("Could not load startup timeline: %1").arg(e.what()),true);
    }
}
QtStartupTimelineEditor::~QtStartupTimelineEditor(){clearPreview();}
void QtStartupTimelineEditor::buildUi() {
    setStyleSheet(
        "QDialog{background:#101925;color:#d9e6f4}"
        "QLabel{color:#bdcde0}"
        "QTableWidget{background:#162534;alternate-background-color:#1b2c3c;"
          "gridline-color:#39495c;color:#f1f4f8;selection-background-color:#35658b}"
        "QHeaderView::section{background:#293b4f;color:#eef3fa;padding:5px;"
          "border:1px solid #45566a}"
        "QPushButton{background:#243950;color:#eef4f9;padding:6px 11px;"
          "border:1px solid #49647d;border-radius:4px}"
        "QPushButton:hover{background:#355b80}"
        "QComboBox{background:#243950;color:#f4f6fa;padding:4px}"
        "QSlider::groove:horizontal{background:#334b60;height:5px}"
        "QSlider::handle:horizontal{background:#77bade;width:12px;margin:-4px 0}");
    auto* outer=new QVBoxLayout(this);
    auto* header=new QHBoxLayout;
    auto addButton=[&](QBoxLayout* layout,QString title,
                       char const* name,std::function<void()> cb) {
        auto* button=new QPushButton(title,this);
        button->setObjectName(name);
        connect(button,&QPushButton::clicked,this,[cb=std::move(cb)]{cb();});
        layout->addWidget(button);
        return button;
    };
    addButton(header,"Open...", "startupOpen",[this]{
        auto chosen=QFileDialog::getOpenFileName(this,"Open Startup Timeline",
            qstring(file_),"Startup Manifest (*.json)");
        if(chosen.isEmpty())return;
        try {loadFile(pathFrom(chosen));}
        catch(std::exception const& e){setStatus(e.what(),true);}
    });
    addButton(header,"Save","startupSave",[this]{saveFile();});
    addButton(header,"Save As...","startupSaveAs",[this]{saveAs();});
    undo_button_=addButton(header,"Undo","startupUndo",[this]{undoDocument();});
    redo_button_=addButton(header,"Redo","startupRedo",[this]{redoDocument();});
    addButton(header,"Cinematic Preview","startupCinema",[this]{openCinematicPreview();});
    addButton(header,"Export MP4","startupExportVideo",[this]{chooseVideoExport();});
    auto* snap=new QComboBox(this);
    snap->setObjectName("startupSnap");
    snap->addItems({"Snap Off","10 ms","25 ms","50 ms","100 ms","250 ms"});
    snap->setCurrentIndex(2);
    connect(snap,QOverload<int>::of(&QComboBox::currentIndexChanged),
        this,[this](int i){setSnapMs(std::array<int,6>{0,10,25,50,100,250}[std::size_t(i)]);});
    header->addWidget(snap);
    addButton(header,"Reload","startupReload",[this]{
        if(dirty_) {
            auto ok=QMessageBox::question(this,"Discard changes?",
                "Reload the timeline and discard unsaved edits?");
            if(ok!=QMessageBox::Yes)return;
        }
        try {loadFile(file_);}
        catch(std::exception const& e){setStatus(e.what(),true);}
    });
    header->addStretch();
    provider_choice_=new QComboBox(this);
    provider_choice_->setObjectName("startupPreviewProvider");
    provider_choice_->addItems({"Vulkan","D3D12"});
    header->addWidget(new QLabel("GPU Preview:",this));
    header->addWidget(provider_choice_);
    addButton(header,"Activate GPU Preview","startupActivateGpu",
              [this]{startGpuPreview();});
    outer->addLayout(header);

    auto* description=new QLabel(
        "Drag timeline to scrub. Double-click a logo lane to create a keyframe. "
        "Purple = image/text clip; turquoise = overlapping transition. "
        "Golden diamonds = keyframes; audio = real logo.mp3 RMS.",this);
    description->setWordWrap(true);
    outer->addWidget(description);

    auto* timelineScroll=new QScrollArea(this);
    timelineScroll->setObjectName("startupTimelineScroll");
    timelineScroll->setWidgetResizable(true);
    canvas_=new StartupTimelineCanvas(timelineScroll);
    timelineScroll->setWidget(canvas_);
    canvas_->setAcceptDrops(true);
    canvas_->installEventFilter(this);
    timelineScroll->setMinimumHeight(270);
    outer->addWidget(timelineScroll,3);
    canvas_->onScrub=[this](int ms){scrubAudition(ms);};
    canvas_->onSelect=[this](int index) {
        selected_logo_=index;
        QSignalBlocker b(logos_);
        logos_->setCurrentCell(index,0);
        canvas_->setSelection(index);
        refreshSelection();
    };
    canvas_->onAddKeyframe=[this](int ms){addKeyframe(ms);};
    canvas_->onMoveKeyframe=[this](int logo,int key,int ms,bool commit){
        moveKeyframe(logo,key,ms,commit);
    };

    auto* control=new QHBoxLayout;
    addButton(control,"Play / Pause","startupPlay",[this]{togglePlayback();});
    addButton(control,"Stop","startupStop",[this]{
        clock_.stop();scrub_timer_.stop();scrub_stop_timer_.stop();
        audition_audio_.reset();audition_sequence_.reset();seek(0);
    });
    position_=new QLabel("00:00.000",this);
    position_->setObjectName("startupPlayheadLabel");
    control->addWidget(position_);
    scrub_=new QSlider(Qt::Horizontal,this);
    scrub_->setObjectName("startupScrub");
    scrub_->setRange(0,180000);
    control->addWidget(scrub_,1);
    provider_=new QLabel("GPU: not initialized",this);
    provider_->setObjectName("startupGpuStatus");
    control->addWidget(provider_);
    outer->addLayout(control);
    connect(scrub_,&QSlider::valueChanged,this,[this](int ms){
        if(!updating_)scrubAudition(ms);
    });

    auto* splitter=new QSplitter(Qt::Vertical,this);
    splitter->setObjectName("startupTracksSplitter");
    outer->addWidget(splitter,6);
    auto* logoPanel=new QWidget(splitter);
    auto* logoLayout=new QVBoxLayout(logoPanel);
    logoLayout->setContentsMargins(0,0,0,0);
    logoLayout->addWidget(new QLabel("Visual Tracks — Logo / VFS Path / "
        "Start / Duration / Transition / Overlap / Effect",logoPanel));
    logos_=table(logoPanel,{"Name","YTD path","Start ms","Duration ms",
           "Transition","Blend ms","Effect"},"startupLogoTracks");
    logoLayout->addWidget(logos_);
    logos_->setAcceptDrops(true);
    logos_->viewport()->setAcceptDrops(true);
    logos_->viewport()->installEventFilter(this);
    auto* logoControls=new QHBoxLayout;
    addButton(logoControls,"+ Logo","startupAddLogo",[this]{addLogo();});
    addButton(logoControls,"− Logo","startupRemoveLogo",[this]{removeLogo();});
    addButton(logoControls,"Move Up","startupLogoUp",[this]{moveLogo(-1);});
    addButton(logoControls,"Move Down","startupLogoDown",[this]{moveLogo(1);});
    logoControls->addStretch();
    logoLayout->addLayout(logoControls);
    splitter->addWidget(logoPanel);

    auto* bottom=new QSplitter(Qt::Horizontal,splitter);
    auto* keyPanel=new QWidget(bottom);
    auto* keyLayout=new QVBoxLayout(keyPanel);
    keyLayout->setContentsMargins(0,0,0,0);
    keyLayout->addWidget(new QLabel("Selected Logo — Visual Keyframes",keyPanel));
    keys_=table(keyPanel,{"Time ms","Opacity","Scale","Offset X","Offset Y",
                         "Easing"},"startupKeyframes");
    keyLayout->addWidget(keys_);
    auto* keyButtons=new QHBoxLayout;
    addButton(keyButtons,"+ Keyframe","startupAddKeyframe",[this]{addKeyframe();});
    addButton(keyButtons,"− Keyframe","startupRemoveKeyframe",
              [this]{removeKeyframe();});
    keyButtons->addStretch();keyLayout->addLayout(keyButtons);
    bottom->addWidget(keyPanel);

    auto* audioPanel=new QWidget(bottom);
    auto* audioLayout=new QVBoxLayout(audioPanel);
    audioLayout->setContentsMargins(0,0,0,0);
    audioLayout->addWidget(new QLabel(
        "NAC Sound Events — Absolute & Clip-local Tracks",audioPanel));
    audio_=table(audioPanel,{"Scope","NAC asset","Track ID","At ms",
           "Length ms","Gain"},"startupAudioTracks");
    audioLayout->addWidget(audio_);
    audio_->setAcceptDrops(true);
    audio_->viewport()->setAcceptDrops(true);
    audio_->viewport()->installEventFilter(this);
    auto* audioButtons=new QHBoxLayout;
    addButton(audioButtons,"+ Clip Cue","startupAddClipAudio",[this]{addAudioCue();});
    addButton(audioButtons,"+ Global Cue","startupAddGlobalAudio",[this]{
        QJsonArray cues=manifest_.value("audio_cues").toArray();
        cues.append(QJsonObject{{"asset","boot/logo.nac"},
            {"track_id",3942835354.0},{"at_ms",0},{"duration_ms",500},
            {"fade_in_ms",0},{"fade_out_ms",120},{"gain",0.35}});
        manifest_.insert("audio_cues",cues);
        notifyEdited("Added timeline-level NAC voice");refreshSelection();refreshTimeline();
    });
    addButton(audioButtons,"− Cue","startupRemoveAudio",[this]{removeAudioCue();});
    audioLayout->addLayout(audioButtons);
    bottom->addWidget(audioPanel);
    bottom->setStretchFactor(0,1);bottom->setStretchFactor(1,1);
    splitter->setStretchFactor(0,2);splitter->setStretchFactor(1,2);

    auto* previewPanel=new QGroupBox("Live Startup GPU Preview — Player Render Provider",this);
    previewPanel->setObjectName("startupPreviewPanel");
    auto* previewLayout=new QVBoxLayout(previewPanel);
    preview_surface_=new QWidget(previewPanel);
    preview_surface_->setObjectName("startupGpuSurface");
    preview_surface_->setMinimumHeight(180);
    preview_surface_->setAttribute(Qt::WA_NativeWindow,true);
    preview_surface_->setStyleSheet("background:#090d16");
    previewLayout->addWidget(preview_surface_);
    preview_surface_->setAcceptDrops(true);
    preview_surface_->installEventFilter(this);
    outer->addWidget(previewPanel,3);

    status_=new QLabel("Ready",this);
    status_->setObjectName("startupTimelineStatus");
    status_->setWordWrap(true);
    outer->addWidget(status_);

    connect(logos_,&QTableWidget::currentCellChanged,this,
            [this](int row,int,int,int){
        if(updating_||row<0)return;
        selected_logo_=row;
        canvas_->setSelection(row);
        refreshSelection();
    });
    connect(logos_,&QTableWidget::cellChanged,this,
            [this](int row,int col){if(!updating_)applyLogoCell(row,col);});
    connect(keys_,&QTableWidget::cellChanged,this,
            [this](int row,int col){if(!updating_)applyKeyCell(row,col);});
    connect(audio_,&QTableWidget::cellChanged,this,
            [this](int row,int col){if(!updating_)applyAudioCell(row,col);});
    auto* undoShortcut=new QShortcut(QKeySequence::Undo,this);
    connect(undoShortcut,&QShortcut::activated,this,[this]{undoDocument();});
    auto* redoShortcut=new QShortcut(QKeySequence::Redo,this);
    connect(redoShortcut,&QShortcut::activated,this,[this]{redoDocument();});
    connect(&clock_,&QTimer::timeout,this,[this]{updatePlayback();});
    clock_.setInterval(16);
    scrub_timer_.setSingleShot(true);
    scrub_stop_timer_.setSingleShot(true);
    connect(&scrub_timer_,&QTimer::timeout,this,[this]{auditionScrub();});
    connect(&scrub_stop_timer_,&QTimer::timeout,this,[this]{
        if(!clock_.isActive())audition_audio_.reset();
    });
}
void QtStartupTimelineEditor::setStatus(QString const& value,bool warning) {
    if(!status_)return;
    status_->setStyleSheet(warning?"color:#ef9b9b":"color:#a9ccdb");
    status_->setText(value);
}
bool QtStartupTimelineEditor::validateDocument(QString* diagnostic) const {
    try {
        auto data=QJsonDocument(manifest_).toJson(QJsonDocument::Compact);
        auto parsed=startup_logos::parse_json(bytes(data));
        if(parsed.cards.empty()&&parsed.enabled)
            throw std::invalid_argument("Enabled startup timeline requires one or more logos");
        if(diagnostic)diagnostic->clear();
        return true;
    }catch(std::exception const& e) {
        if(diagnostic)*diagnostic=QString::fromUtf8(e.what());
        return false;
    }
}
void QtStartupTimelineEditor::setDocument(QJsonObject value) {
    clock_.stop();scrub_timer_.stop();scrub_stop_timer_.stop();
    audition_audio_.reset();audition_sequence_.reset();
    manifest_=std::move(value);
    dirty_=true;
    if(command_history_)
        command_history_->reset(bytes(QJsonDocument(manifest_)
                                       .toJson(QJsonDocument::Compact)));
    updateCommandButtons();
    playhead_ms_=0;
    selected_logo_=0;
    loadWaveform();
    refreshAll(false);
}
void QtStartupTimelineEditor::loadFile(fs::path const& path) {
    QFile in(qstring(path));
    if(!in.open(QIODevice::ReadOnly) || in.size()>262144)
        throw std::runtime_error("Cannot read Startup Timeline JSON (limit 256 KiB)");
    QByteArray raw=in.readAll();
    QJsonParseError error;
    auto parsed=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError||!parsed.isObject())
        throw std::invalid_argument("Startup Timeline is not a valid JSON object");
    startup_logos::parse_json(bytes(raw)); // identical parser as Player
    file_=path;
    source_digest_=QCryptographicHash::hash(raw,QCryptographicHash::Sha256);
    setDocument(parsed.object());
    loadHistory();
    dirty_=false;
    setStatus(QString("Loaded %1 (%2 logos)").arg(qstring(path)).arg(logoCount()));
}
bool QtStartupTimelineEditor::saveFile() {
    QString error;
    if(!validateDocument(&error)) {
        setStatus("Cannot save invalid timeline: "+error,true);
        return false;
    }
    if(file_.empty())return false;
    QFile old(qstring(file_));
    if(old.exists() && source_digest_.isEmpty()){
        setStatus("Timeline created externally: reload before saving",true);
        return false;
    }
    if(old.exists() && !source_digest_.isEmpty()) {
        if(!old.open(QIODevice::ReadOnly)) {
            setStatus("Cannot check existing timeline for external modifications",true);
            return false;
        }
        auto digest=QCryptographicHash::hash(old.readAll(),QCryptographicHash::Sha256);
        if(digest!=source_digest_) {
            setStatus("Timeline changed on disk: reload or Save As to avoid overwriting",true);
            return false;
        }
    }
    QFileInfo info(qstring(file_));
    if(!QDir().mkpath(info.absolutePath())) {
        setStatus("Cannot create project ui/startup directory",true);
        return false;
    }
    QByteArray raw=QJsonDocument(manifest_).toJson(QJsonDocument::Indented);
    QSaveFile out(qstring(file_));
    if(!out.open(QIODevice::WriteOnly) ||
       out.write(raw)!=raw.size() || !out.commit()) {
        setStatus("Atomic write of Startup Timeline failed",true);
        return false;
    }
    source_digest_=QCryptographicHash::hash(raw,QCryptographicHash::Sha256);
    dirty_=false;
    const bool saved_history=persistHistory();
    setStatus(QString("Saved %1 (%2 logos)%3").arg(qstring(file_)).arg(logoCount())
        .arg(saved_history?QString{}:QString("; history could not be persisted")),
        !saved_history);
    return true;
}
void QtStartupTimelineEditor::saveAs() {
    auto file=QFileDialog::getSaveFileName(this,"Save Startup Timeline",
        qstring(file_),"Startup Manifest (*.json)");
    if(file.isEmpty())return;
    auto previous=file_;
    auto hash=source_digest_;
    file_=pathFrom(file);source_digest_.clear();
    QFile destination(file);
    if(destination.exists() && destination.open(QIODevice::ReadOnly))
        source_digest_=QCryptographicHash::hash(destination.readAll(),QCryptographicHash::Sha256);
    destination.close();
    if(!saveFile()) {
        file_=std::move(previous);
        source_digest_=std::move(hash);
    }
}
void QtStartupTimelineEditor::notifyEdited(QString const& why) {
    dirty_=true;
    if(command_history_&&!suppress_history_)
        command_history_->execute({
            bytes(QJsonDocument(manifest_).toJson(QJsonDocument::Compact)),
            why.toStdString(),command_history_->revision()});
    updateCommandButtons();
    setWindowTitle("NorthStar — Startup Timeline Sequencer *");
    setStatus(why);
}
void QtStartupTimelineEditor::loadWaveform() {
    waveform_.clear();waveform_step_ms_=20;
    const auto ref=manifest_.value("audio_envelope").toString();
    if(ref.isEmpty()||ref.startsWith('/')||ref.contains("..")||ref.contains('\\'))
        return;
    for(auto const& candidate:{
            project_root_/"assets"/pathFrom(ref),
            shared_root_/pathFrom(ref)}) {
        QFile file(qstring(candidate));
        if(!file.open(QIODevice::ReadOnly)||file.size()>262144)continue;
        auto doc=QJsonDocument::fromJson(file.readAll());
        if(!doc.isObject())continue;
        auto object=doc.object();
        auto levels=object.value("levels").toArray();
        auto step=object.value("interval_ms").toInt(20);
        if(levels.isEmpty()||levels.size()>4096||step<5||step>100)continue;
        waveform_step_ms_=step;
        waveform_.reserve(levels.size());
        for(auto val:levels)waveform_.push_back(
            std::clamp(val.toInt(),0,255));
        return;
    }
}
void QtStartupTimelineEditor::refreshTimeline() {
    try {
        auto config=startup_logos::parse_json(bytes(
            QJsonDocument(manifest_).toJson(QJsonDocument::Compact)));
        canvas_->setData(config,waveform_,waveform_step_ms_,selected_logo_);
        int duration=config.cards.empty()?0:int(config.cards.back().start_ms+
            config.cards.back().duration_ms);
        {QSignalBlocker b(scrub_);
            scrub_->setRange(0,std::max(1,duration));}
        canvas_->setPlayhead(playhead_ms_);
        setStatus(QString("Timeline: %1 logos | %2 s | %3 audio cues | waveform %4 samples")
            .arg(config.cards.size()).arg(duration/1000.,0,'f',3)
            .arg(config.audio_cues.size()).arg(waveform_.size()));
    }catch(std::exception const& e) {
        setStatus(QString("Invalid timeline: %1").arg(e.what()),true);
    }
}
void QtStartupTimelineEditor::refreshAll(bool keepSelection) {
    QSignalBlocker blockers(logos_);
    updating_=true;
    auto array=manifest_.value("logos").toArray();
    Config parsed;
    try{parsed=startup_logos::parse_json(bytes(QJsonDocument(
        manifest_).toJson(QJsonDocument::Compact)));}
    catch(...) {}
    if(!keepSelection)selected_logo_=0;
    selected_logo_=array.isEmpty()?0:std::clamp(selected_logo_,0,int(array.size())-1);
    logos_->setRowCount(array.size());
    for(int row=0;row<array.size();++row) {
        auto o=array[row].toObject();
        const auto start=o.contains("start_ms")?
            QString::number(integer(o,"start_ms")):
            (row<int(parsed.cards.size())?
                QString("auto (%1)").arg(parsed.cards[std::size_t(row)].start_ms):
                QString("auto"));
        QStringList values={
            string(o,"name"),o.value("path").toString(o.value("image").toString()),
            start,QString::number(integer(o,"duration_ms",1100)),
            o.value("transition").toString("cut"),
            QString::number(integer(o,"transition_ms")),
            o.value("effect").toString("fade")};
        for(int col=0;col<values.size();++col)
            logos_->setItem(row,col,cell(values[col]));
    }
    if(!array.isEmpty())logos_->setCurrentCell(selected_logo_,0);
    updating_=false;
    refreshSelection();
    refreshTimeline();
    updateGpuPreview();
}
void QtStartupTimelineEditor::refreshSelection() {
    if(!keys_||!audio_)return;
    QSignalBlocker keyBlock(keys_),audioBlock(audio_);
    updating_=true;
    auto logos=manifest_.value("logos").toArray();
    auto selected=selected_logo_<logos.size()?
        logos[selected_logo_].toObject():QJsonObject{};
    auto keys=selected.value("keyframes").toArray();
    keys_->setRowCount(keys.size());
    for(int row=0;row<keys.size();++row) {
        auto k=keys[row].toObject();
        QStringList cells={
            QString::number(integer(k,"time_ms")),
            QString::number(floating(k,"opacity",1.)),
            QString::number(floating(k,"scale",1.)),
            QString::number(floating(k,"offset_x")),
            QString::number(floating(k,"offset_y")),
            k.value("easing").toString("smoothstep")};
        for(int col=0;col<cells.size();++col)
            keys_->setItem(row,col,cell(cells[col]));
    }
    auto global=manifest_.value("audio_cues").toArray();
    auto local=selected.value("audio_cues").toArray();
    audio_->setRowCount(global.size()+local.size());
    for(int row=0;row<audio_->rowCount();++row) {
        const bool isGlobal=row<global.size();
        auto cue=(isGlobal?global[row]:local[row-global.size()]).toObject();
        QStringList texts={
            isGlobal?"Global":"Logo",
            string(cue,"asset"),
            QString::number(quint64(cue.value("track_id").toDouble())),
            QString::number(integer(cue,"at_ms")),
            QString::number(integer(cue,"duration_ms")),
            QString::number(floating(cue,"gain",.35))};
        for(int col=0;col<texts.size();++col) {
            auto* item=cell(texts[col]);
            if(col==0)item->setFlags(item->flags()&~Qt::ItemIsEditable);
            audio_->setItem(row,col,item);
        }
    }
    updating_=false;
}
void QtStartupTimelineEditor::applyLogoCell(int row,int col) {
    auto array=manifest_.value("logos").toArray();
    if(row<0||row>=array.size())return;
    QJsonObject obj=array[row].toObject();
    try {
        const auto value=cellText(logos_,row,col);
        switch(col) {
        case 0:obj.insert("name",value);break;
        case 1:obj.insert("path",value);obj.remove("image");break;
        case 2:
            if(value.startsWith("auto")||value.isEmpty())obj.remove("start_ms");
            else obj.insert("start_ms",integerText(value));
            break;
        case 3:obj.insert("duration_ms",integerText(value));break;
        case 4:obj.insert("transition",value);break;
        case 5:obj.insert("transition_ms",integerText(value));break;
        case 6:obj.insert("effect",value);break;
        }
        array.replace(row,obj);manifest_.insert("logos",array);
        notifyEdited("Logo clip edited");
        refreshTimeline();updateGpuPreview();
    }catch(std::exception const& e){setStatus(e.what(),true);}
}
void QtStartupTimelineEditor::applyKeyCell(int row,int col) {
    auto logos=manifest_.value("logos").toArray();
    if(selected_logo_>=logos.size())return;
    auto logo=logos[selected_logo_].toObject();
    auto keys=logo.value("keyframes").toArray();
    if(row<0||row>=keys.size())return;
    auto key=keys[row].toObject();
    try {
        auto const value=cellText(keys_,row,col);
        switch(col) {
        case 0:key.insert("time_ms",integerText(value));break;
        case 1:key.insert("opacity",realText(value,1));break;
        case 2:key.insert("scale",realText(value,1));break;
        case 3:key.insert("offset_x",realText(value));break;
        case 4:key.insert("offset_y",realText(value));break;
        case 5:key.insert("easing",value);break;
        }
        keys.replace(row,key);logo.insert("keyframes",keys);
        logos.replace(selected_logo_,logo);manifest_.insert("logos",logos);
        notifyEdited("Animation keyframe edited");
        refreshTimeline();updateGpuPreview();
    }catch(std::exception const& e){setStatus(e.what(),true);}
}
void QtStartupTimelineEditor::applyAudioCell(int row,int col) {
    const auto global=manifest_.value("audio_cues").toArray();
    auto logos=manifest_.value("logos").toArray();
    if(selected_logo_>=logos.size())return;
    auto logo=logos[selected_logo_].toObject();
    auto local=logo.value("audio_cues").toArray();
    bool isGlobal=row<global.size();
    int index=isGlobal?row:row-global.size();
    auto cues=isGlobal?global:local;
    if(index<0||index>=cues.size())return;
    auto cue=cues[index].toObject();
    try {
        auto const value=cellText(audio_,row,col);
        switch(col) {
        case 1:cue.insert("asset",value);break;
        case 2:{
            bool ok=false;
            quint64 id=value.toULongLong(&ok);
            if(!ok || id>UINT32_MAX)throw std::invalid_argument("Invalid NAC track ID");
            cue.insert("track_id",double(id));break;
        }
        case 3:cue.insert("at_ms",integerText(value));break;
        case 4:cue.insert("duration_ms",integerText(value));break;
        case 5:cue.insert("gain",realText(value));break;
        }
        cues.replace(index,cue);
        if(isGlobal)manifest_.insert("audio_cues",cues);
        else {
            logo.insert("audio_cues",cues);
            logos.replace(selected_logo_,logo);manifest_.insert("logos",logos);
        }
        notifyEdited("NAC audio cue edited");
        refreshTimeline();
    }catch(std::exception const& e){setStatus(e.what(),true);}
}
void QtStartupTimelineEditor::seek(int ms) {
    playhead_ms_=std::clamp(ms,0,scrub_?scrub_->maximum():180000);
    if(scrub_){QSignalBlocker b(scrub_);scrub_->setValue(playhead_ms_);}
    if(position_)position_->setText(QString("%1:%2.%3")
        .arg(playhead_ms_/60000,2,10,QChar('0'))
        .arg(playhead_ms_/1000%60,2,10,QChar('0'))
        .arg(playhead_ms_%1000,3,10,QChar('0')));
    if(canvas_)canvas_->setPlayhead(playhead_ms_);
    updateGpuPreview();
}
std::filesystem::path QtStartupTimelineEditor::assetsRoot() const {
    return project_root_/"assets";
}
} // namespace northstarcpp::editor
