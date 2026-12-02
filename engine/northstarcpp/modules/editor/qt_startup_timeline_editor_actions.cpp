// Qt Startup Timeline — actions, project persistence and native GPU preview.
#include "qt_startup_timeline_editor.hpp"
#include "window_startup_logos.hpp"
#include "window_startup_audio.hpp"
#include "../viewport/viewport.hpp"
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QThread>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSlider>
#include <QTableWidget>
#include <QTimer>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace northstarcpp::editor {
namespace fs=std::filesystem;
static QString nativePath(fs::path const& p) {
    auto s=p.u8string();return QString::fromUtf8(s.data(),int(s.size()));
}
static fs::path fromQt(QString const& p) {
    auto b=p.toUtf8();return fs::u8path(std::string(b.constData(),std::size_t(b.size())));
}
static std::string text(QByteArray const& b) {
    return std::string(b.constData(),std::size_t(b.size()));
}
static int num(QJsonObject const& o,char const* k,int fallback=0){
    return o.value(k).toInt(fallback);
}
static QJsonObject at(QJsonArray const& array,int row){
    return row>=0&&row<array.size()?array[row].toObject():QJsonObject{};
}
void QtStartupTimelineEditor::addLogo() {
    auto list=manifest_.value("logos").toArray();
    if(list.size()>=64){setStatus("64-logo limit",true);return;}
    list.append(QJsonObject{
        {"name",QString("TECHNOLOGY %1").arg(list.size()+1)},
        {"path",""},{"effect","fade"},{"transition","cut"},
        {"duration_ms",2000},{"fade_ms",250},
        {"keyframes",QJsonArray{
            QJsonObject{{"time_ms",0},{"opacity",0.}},
            QJsonObject{{"time_ms",400},{"opacity",1.}},
            QJsonObject{{"time_ms",2000},{"opacity",1.}}}}
    });
    manifest_["logos"]=list;selected_logo_=list.size()-1;
    notifyEdited("Added logo; edit its YTD path and animation");
    refreshAll();
}
void QtStartupTimelineEditor::removeLogo() {
    auto list=manifest_.value("logos").toArray();
    if(selected_logo_<0||selected_logo_>=list.size())return;
    list.removeAt(selected_logo_);
    for(int i=0;i<list.size();++i) {
        auto o=list[i].toObject();
        o.remove("start_ms");
        if(i==0){o["transition"]="cut";o["transition_ms"]=0;}
        list.replace(i,o);
    }
    manifest_["logos"]=list;
    selected_logo_=std::max(0,std::min(selected_logo_,int(list.size())-1));
    notifyEdited("Logo removed; starts recalculated");
    refreshAll();
}
void QtStartupTimelineEditor::moveLogo(int delta) {
    auto list=manifest_.value("logos").toArray();
    int next=selected_logo_+delta;
    if(selected_logo_<0||next<0||next>=list.size())return;
    auto first=list[selected_logo_];list.replace(selected_logo_,list[next]);
    list.replace(next,first);
    for(int i=0;i<list.size();++i) {
        auto obj=list[i].toObject();
        obj.remove("start_ms");
        if(i==0){obj["transition"]="cut";obj["transition_ms"]=0;}
        list.replace(i,obj);
    }
    manifest_["logos"]=list;selected_logo_=next;
    notifyEdited("Reordered logos (relative starts updated)");
    refreshAll();
}
void QtStartupTimelineEditor::addKeyframe(int time) {
    auto list=manifest_.value("logos").toArray();
    if(selected_logo_<0||selected_logo_>=list.size())return;
    auto logo=list[selected_logo_].toObject();
    auto keys=logo.value("keyframes").toArray();
    if(keys.size()>=32){setStatus("32-keyframe limit",true);return;}
    int start=0;
    try {
        auto parsed=startup_logos::parse_json(text(
            QJsonDocument(manifest_).toJson(QJsonDocument::Compact)));
        start=int(parsed.cards.at(std::size_t(selected_logo_)).start_ms);
    }catch(...) {}
    if(time<0)time=playhead_ms_;
    time=std::clamp(time-start,0,num(logo,"duration_ms",2000));
    std::vector<QJsonObject> sorted;
    for(auto value:keys) {
        auto entry=value.toObject();
        if(num(entry,"time_ms")==time) {
            setStatus("A keyframe already exists at this local time",true);return;
        }
        sorted.push_back(entry);
    }
    sorted.push_back({{"time_ms",time},{"opacity",1.},{"scale",1.},
                      {"offset_x",0.},{"offset_y",0.},
                      {"easing","smoothstep"}});
    std::stable_sort(sorted.begin(),sorted.end(),[](auto const& a,auto const& b){
        return num(a,"time_ms")<num(b,"time_ms");
    });
    keys=QJsonArray{};
    for(auto const& key:sorted)keys.append(key);
    logo["keyframes"]=keys;list.replace(selected_logo_,logo);
    manifest_["logos"]=list;
    notifyEdited("Added keyframe at "+QString::number(time)+" ms");
    refreshSelection();refreshTimeline();updateGpuPreview();
}
void QtStartupTimelineEditor::removeKeyframe() {
    auto list=manifest_.value("logos").toArray();
    if(selected_logo_>=list.size())return;
    auto logo=list[selected_logo_].toObject();
    auto keys=logo.value("keyframes").toArray();
    int row=keys_->currentRow();
    if(row<0||row>=keys.size())return;
    keys.removeAt(row);logo["keyframes"]=keys;list.replace(selected_logo_,logo);
    manifest_["logos"]=list;
    notifyEdited("Removed selected visual key");
    refreshSelection();refreshTimeline();updateGpuPreview();
}
void QtStartupTimelineEditor::addAudioCue() {
    auto list=manifest_.value("logos").toArray();
    if(selected_logo_<0||selected_logo_>=list.size())return;
    auto logo=list[selected_logo_].toObject();
    auto cues=logo.value("audio_cues").toArray();
    int length=std::min(650,num(logo,"duration_ms",2000));
    cues.append(QJsonObject{
        {"asset","boot/logo.nac"},{"track_id",3942835354.0},
        {"at_ms",0},{"duration_ms",length},{"fade_in_ms",40},
        {"fade_out_ms",std::min(110,length)},{"gain",.35}});
    logo["audio_cues"]=cues;list.replace(selected_logo_,logo);
    manifest_["logos"]=list;
    notifyEdited("Added logo-relative NAC sound event");
    refreshSelection();refreshTimeline();
}
void QtStartupTimelineEditor::removeAudioCue() {
    int row=audio_->currentRow();
    if(row<0)return;
    auto global=manifest_.value("audio_cues").toArray();
    if(row<global.size()) {
        global.removeAt(row);manifest_["audio_cues"]=global;
    } else {
        auto logos=manifest_.value("logos").toArray();
        if(selected_logo_>=logos.size())return;
        auto logo=logos[selected_logo_].toObject();
        auto cues=logo.value("audio_cues").toArray();
        int i=row-global.size();
        if(i<0||i>=cues.size())return;
        cues.removeAt(i);logo["audio_cues"]=cues;
        logos.replace(selected_logo_,logo);manifest_["logos"]=logos;
    }
    notifyEdited("Removed sound cue");
    refreshSelection();refreshTimeline();
}
void QtStartupTimelineEditor::togglePlayback() {
    if(clock_.isActive()){
        clock_.stop();audition_audio_.reset();audition_sequence_.reset();
        setStatus("Paused. Play resumes at the selected time");
        return;
    }
    QString error;
    if(!validateDocument(&error)){setStatus("Fix manifest: "+error,true);return;}
    try {
        scrub_timer_.stop();scrub_stop_timer_.stop();
        audition_audio_.reset();
        playback_origin_ms_=playhead_ms_>=scrub_->maximum()?0:playhead_ms_;
        auto config=startup_logos::parse_json(text(
            QJsonDocument(manifest_).toJson(QJsonDocument::Compact)));
        audition_sequence_=std::make_unique<startup_logos::Sequence>();
        audition_sequence_->configure(config);
        if(!config.audio_cues.empty()) {
            audition_audio_=std::make_unique<startup_logos::AudioPlayback>(
                project_root_,shared_root_);
            if(!config.audio_envelope.empty())
                audition_audio_->load_reactivity(config.audio_envelope);
        }
        UiDocument initial;
        auto const origin=startup_logos::Clock::time_point{};
        audition_sequence_->sample(origin,initial);
        audition_sequence_->sample(origin+
            std::chrono::milliseconds(playback_origin_ms_),initial);
        // Consume already-due events once. seek() starts only still-active
        // cues, sliced at the corresponding source PCM frame.
        (void)audition_sequence_->due_audio();
        if(audition_audio_)audition_audio_->seek(
            std::uint32_t(playback_origin_ms_),config.audio_cues);
        seek(playback_origin_ms_);
        elapsed_.start();clock_.start();
        setStatus("Playing Startup Timeline: native GPU and NAC sound tracks");
    }catch(std::exception const& e) {
        audition_audio_.reset();audition_sequence_.reset();
        setStatus("Cannot audition NAC soundtrack: "+QString(e.what()),true);
    }
}
void QtStartupTimelineEditor::updatePlayback() {
    int position=playback_origin_ms_+int(elapsed_.elapsed());
    if(audition_audio_) {
        const auto device=audition_audio_->device_timeline_ms(
            startup_logos::Clock::now());
        if(device)position=std::max(playhead_ms_,int(*device));
    }
    if(position>=scrub_->maximum()) {
        clock_.stop();audition_audio_.reset();audition_sequence_.reset();
        seek(scrub_->maximum());setStatus("Startup sequence completed");return;
    }
    if(audition_sequence_) {
        try {
            UiDocument unused;
            audition_sequence_->sample(startup_logos::Clock::time_point{}+
                std::chrono::milliseconds(position),unused);
            auto due=audition_sequence_->due_audio();
            if(audition_audio_)audition_audio_->tick(
                std::uint32_t(position),due);
        }catch(std::exception const& e) {
            audition_audio_.reset();
            setStatus("NAC preview stopped; visual track continues: "+
                      QString(e.what()),true);
        }
    }
    seek(position);
}
void QtStartupTimelineEditor::scrubAudition(int ms) {
    clock_.stop();scrub_timer_.stop();scrub_stop_timer_.stop();
    audition_audio_.reset();audition_sequence_.reset();
    seek(ms);
    // Debounce mouse movement to avoid restarting the device every pixel.
    scrub_timer_.start(80);
}
void QtStartupTimelineEditor::auditionScrub() {
    if(clock_.isActive()||!validateDocument())return;
    try {
        auto config=startup_logos::parse_json(text(
            QJsonDocument(manifest_).toJson(QJsonDocument::Compact)));
        if(config.audio_cues.empty())return;
        audition_audio_=std::make_unique<startup_logos::AudioPlayback>(
            project_root_,shared_root_);
        audition_audio_->seek(std::uint32_t(playhead_ms_),config.audio_cues,120);
        scrub_stop_timer_.start(140);
    }catch(std::exception const& ex){
        audition_audio_.reset();
        setStatus("Audio scrub failed: "+QString::fromUtf8(ex.what()),true);
    }
}
bool QtStartupTimelineEditor::validateForPreview() {
    QString error;
    if(validateDocument(&error))return true;
    setStatus("GPU preview requires valid logo timeline: "+error,true);
    return false;
}
void QtStartupTimelineEditor::startGpuPreview() {
    if(!validateForPreview())return;
#ifdef _WIN32
    clearPreview();
    auto choice=provider_choice_->currentIndex()==0?
        QByteArray("vulkan"):QByteArray("d3d12");
    QByteArray previous=qgetenv("NORTHSTARCPP_RENDER_PROVIDER");
    bool had=qEnvironmentVariableIsSet("NORTHSTARCPP_RENDER_PROVIDER");
    try {
        // Provider choice is sampled by the constructor. Restore the global
        // environment immediately; existing QtEditor viewports are untouched.
        qputenv("NORTHSTARCPP_RENDER_PROVIDER",choice);
        try {
            gpu_=std::make_unique<Viewport>(
                reinterpret_cast<HWND>(preview_surface_->winId()),false);
        }catch(...) {
            if(had)qputenv("NORTHSTARCPP_RENDER_PROVIDER",previous);
            else qunsetenv("NORTHSTARCPP_RENDER_PROVIDER");
            throw;
        }
        if(had)qputenv("NORTHSTARCPP_RENDER_PROVIDER",previous);
        else qunsetenv("NORTHSTARCPP_RENDER_PROVIDER");
        gpu_->set_asset_sources(project_root_,{},{},shared_root_);
        provider_->setText("GPU: "+QString::fromStdString(
            gpu_->renderer_provider_name()));
        updateGpuPreview();
    }catch(std::exception const& e) {
        if(had)qputenv("NORTHSTARCPP_RENDER_PROVIDER",previous);
        else qunsetenv("NORTHSTARCPP_RENDER_PROVIDER");
        clearPreview();
        setStatus("GPU preview could not initialize: "+QString(e.what()),true);
    }
#else
    setStatus("GPU Startup Preview is supported in Windows Qt builds",true);
#endif
}
void QtStartupTimelineEditor::updateGpuPreview() {
    if(!validateForPreview())return;
    if(gpu_)previewFrame(*gpu_);
    if(cinema_gpu_)previewFrame(*cinema_gpu_);
}
bool QtStartupTimelineEditor::previewFrame(Viewport& renderer) {
    try {
        auto config=startup_logos::parse_json(text(
            QJsonDocument(manifest_).toJson(QJsonDocument::Compact)));
        startup_logos::Sequence sequencer;
        sequencer.configure(config);
        auto begin=startup_logos::Clock::time_point{};
        UiDocument frame;
        sequencer.sample(begin,frame);
        int time=std::clamp(playhead_ms_,0,
            std::max(0,int(sequencer.total_duration_ms())-1));
        sequencer.sample(begin+std::chrono::milliseconds(time),frame);
        float phase=0.f,level=0.f,clip_seconds=4.3f;
        bool react=false;
        std::array<float,3> onsets{.14f,.385f,.63f};
        std::optional<std::array<float,3>> spectrum;
        for(auto const& c:config.cards){
            if(c.effect!="audio_ripple"||time<int(c.start_ms)||
               time>=int(c.start_ms+c.duration_ms))continue;
            phase=float(time-int(c.start_ms))/float(c.duration_ms);
            clip_seconds=float(c.duration_ms)/1000.f;
            QJsonArray rises;
            if(!config.audio_envelope.empty()){
                auto ref=fromQt(QString::fromStdString(config.audio_envelope));
                for(auto const& path:{project_root_/"assets"/ref,shared_root_/ref}){
                    QFile f(nativePath(path));
                    if(f.open(QIODevice::ReadOnly)){
                        auto const bytes=f.readAll();
                        rises=QJsonDocument::fromJson(bytes)
                            .object().value("ripple_onsets_ms").toArray();
                        if(rises.size()==3) {
                            const auto env=startup_logos::AudioEnvelope::parse(text(bytes));
                            spectrum=env.bands_at(std::uint32_t(time));
                            level=env.level_at(std::uint32_t(time));
                            break;
                        }
                    }
                }
            }
            if(rises.size()==3 && !waveform_.isEmpty()){
                react=true;
                for(int i=0;i<3;++i)
                    onsets[std::size_t(i)]=float(rises[i].toInt())/
                        float(c.duration_ms);
                int index=std::clamp(time/std::max(1,waveform_step_ms_),0,
                                    int(waveform_.size())-1);
                if(!spectrum)level=waveform_[index]/255.f;
            }
            break;
        }
        if(config.volumetric_background) {
            if(!spectrum && !config.audio_envelope.empty()) {
                auto ref=fromQt(QString::fromStdString(config.audio_envelope));
                for(auto const& path:{project_root_/"assets"/ref,shared_root_/ref}) {
                    QFile f(nativePath(path));
                    if(f.open(QIODevice::ReadOnly)) {
                        auto env=startup_logos::AudioEnvelope::parse(text(f.readAll()));
                        spectrum=env.bands_at(std::uint32_t(time));
                        level=env.level_at(std::uint32_t(time));
                        break;
                    }
                }
            }
            renderer.set_startup_volume(float(time)/1000.f,
                startup_logos::volume_visibility(std::uint32_t(time),sequencer.total_duration_ms()),
                startup_logos::gpu_logo_pose(config,std::uint32_t(time)));
        } else renderer.set_startup_volume();
        if(startup_logos::gpu_logo_motion(config)) {
            if(!react)onsets={.56f/clip_seconds,1.06f/clip_seconds,1.94f/clip_seconds};
            react=true;
        }
        renderer.set_startup_logo_reveal(react,phase,level,onsets,spectrum,clip_seconds);
        renderer.set_ui_document(std::move(frame));
        Scene empty;empty.version=3;empty.name="Startup Timeline Preview";
        renderer.draw(empty,-2,false,nullptr,nullptr,false);
        return true;
    }catch(std::exception const& e){
        setStatus("GPU preview failed: "+QString(e.what()),true);
        return false;
    }
}
QImage QtStartupTimelineEditor::captureGpuPreview(){
    if(!gpu_)return {};
    return captureFrame(*gpu_);
}
QImage QtStartupTimelineEditor::captureFrame(Viewport& renderer){
    Scene scene;scene.version=3;scene.name="Startup Timeline GPU capture";
    renderer.draw(scene,-2,false,nullptr,nullptr,false);
    if(!renderer.request_scene_frame_capture()) {
        setStatus("Native renderer rejected GPU frame capture request",true);
        return {};
    }
    renderer.draw(scene,-2,false,nullptr,nullptr,false);
    for(int attempt=0;attempt<300;++attempt){
        auto frame=renderer.read_scene_frame_capture();
        if(frame && frame->width>0 && frame->height>0 &&
           frame->rgba.size()>=std::size_t(frame->width)*frame->height*4u){
            QImage pixels(frame->rgba.data(),int(frame->width),
                int(frame->height),int(frame->width*4),QImage::Format_RGBA8888);
            return pixels.copy(); // capture must own bytes after GPU staging retires
        }
        QThread::msleep(3);
    }
    setStatus("GPU capture request accepted, but no completed framebuffer returned",true);
    return {};
}
void QtStartupTimelineEditor::clearPreview(){
    clock_.stop();scrub_timer_.stop();scrub_stop_timer_.stop();
    releaseCinematicPreview();
    gpu_.reset();
    audition_audio_.reset();
    audition_sequence_.reset();
    if(provider_)provider_->setText("GPU: not initialized");
}
void openStartupTimelineEditor(QWidget* parent,
    fs::path const& project_root,fs::path const& shared_assets,
    std::shared_ptr<api::EngineApiRegistry> registry){
    // Modal exec() makes Content Browser asset drag impossible.
    // Parent-owned nonmodal window stays interactive beside the editor.
    const auto target=(project_root/"assets/ui/startup/logos.json")
        .lexically_normal();
    for(auto* widget:parent->findChildren<QWidget*>(
            "startupTimelineEditor")) {
        auto* open=dynamic_cast<QtStartupTimelineEditor*>(widget);
        if(!open || open->activeFile().lexically_normal()!=target)continue;
        open->show();open->raise();open->activateWindow();
        return;
    }
    auto* editor=new QtStartupTimelineEditor(parent,project_root,shared_assets,
                                              std::move(registry));
    editor->setAttribute(Qt::WA_DeleteOnClose,true);
    editor->setWindowModality(Qt::NonModal);
    editor->show();
}
} // namespace northstarcpp::editor
