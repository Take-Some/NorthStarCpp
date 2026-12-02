// Native Startup Timeline extension: revisioned commands, drag & drop,
// snap-to-grid keyframe retiming and independent native GPU cinematic window.
#include "qt_startup_timeline_editor.hpp"
#include "window_startup_logos.hpp"
#include "../viewport/viewport.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/nac.hpp>
#include <QInputDialog>
#include <QApplication>
#include <QBoxLayout>
#include <QByteArray>
#include <QComboBox>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QUrl>
#include <QDir>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QFile>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#endif
namespace northstarcpp::editor {
namespace fs=std::filesystem;
namespace {
std::string compact(QJsonObject const& o){
    const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Compact);
    return std::string(bytes.constData(),std::size_t(bytes.size()));
}
QJsonObject parse(std::string const& s) {
    const auto doc=QJsonDocument::fromJson(QByteArray::fromStdString(s));
    if(!doc.isObject())throw std::invalid_argument("Invalid command document JSON");
    return doc.object();
}
QString qpath(fs::path const& p) {
    auto u=p.u8string();return QString::fromUtf8(u.data(),int(u.size()));
}
QString candidateReference(QString const& raw,fs::path const& project,fs::path const& shared) {
    QString value=raw.trimmed().replace('\\','/');
    if(value.contains('\n'))value=value.section('\n',0,0).trimmed();
    // Content Browser emits VFS refs. Absolute File Explorer drops are only
    // accepted from canonical project/shared assets roots, never arbitrary paths.
    if(value.startsWith("file://",Qt::CaseInsensitive))
        value=QUrl(value).toLocalFile();
    auto at=value.indexOf('@');
    QString base=at>=0?value.left(at):value;
    if(QDir::isAbsolutePath(base)) {
        const auto resolved=QFileInfo(base).canonicalFilePath();
        if(resolved.isEmpty())return {};
        QString relative;
        bool recognized=false;
        for(auto const& root:{project/"assets",shared}) {
            if(root.empty())continue;
            const auto canonical=QFileInfo(qpath(root)).canonicalFilePath();
            if(canonical.isEmpty())continue;
            QString prefix=canonical;
            if(!prefix.endsWith('/'))prefix+='/';
            if(resolved.startsWith(prefix,Qt::CaseInsensitive)) {
                relative=resolved.mid(prefix.size());recognized=true;break;
            }
        }
        if(!recognized)return {};
        value=relative+(at>=0?value.mid(at):QString{});
    }
    if(value.startsWith('/')||value.contains("..")||
       value.contains(':')||value.contains('\\'))return {};
    return value;
}
QString referenceFrom(QMimeData const* mime,fs::path const& project,
                     fs::path const& shared) {
    if(!mime)return {};
    QString raw;
    if(mime->hasFormat("application/x-northstar-asset-reference"))
        raw=QString::fromUtf8(mime->data("application/x-northstar-asset-reference"));
    else if(mime->hasUrls() && mime->urls().size()==1)
        raw=mime->urls().first().toLocalFile();
    else if(mime->hasText())raw=mime->text();
    return candidateReference(raw,project,shared);
}
bool isSupported(QString const& ref) {
    if(startup_logos::safe_image(ref.toStdString()) ||
       startup_logos::safe_audio(ref.toStdString()))return true;
    // Content Browser NAC child: audio/sfx.nac@track-1234.
    auto const at=ref.lastIndexOf("@track-");
    if(at<=0)return false;
    bool ok=false;
    const auto id=ref.mid(at+7).toULongLong(&ok);
    return ok && id<=UINT32_MAX &&
           startup_logos::safe_audio(ref.left(at).toStdString());
}
}
std::filesystem::path QtStartupTimelineEditor::historyPath() const {
    // Keep editor-only state out of cooked assets and scope by manifest path.
    auto absolute=fs::absolute(file_).lexically_normal();
    auto key=QCryptographicHash::hash(qpath(absolute).toUtf8(),
        QCryptographicHash::Sha256).toHex().toStdString();
    return project_root_/".northstar/editor/startup-history"/(key+".json");
}
bool QtStartupTimelineEditor::persistHistory() {
    try {
        if(!command_history_||command_history_->document()!=compact(manifest_))
            return false;
        auto path=historyPath();
        if(!QDir().mkpath(qpath(path.parent_path())))return false;
        auto journal=command_history_->journal();
        QJsonArray steps;
        for(auto const& step:journal.steps)
            steps.append(QJsonObject{{"before",QString::fromStdString(step.before)},
                {"after",QString::fromStdString(step.after)},
                {"description",QString::fromStdString(step.description)}});
        QJsonObject root{{"version",1},
            {"saved_sha256",QString::fromLatin1(source_digest_.toHex())},
            {"cursor",int(journal.cursor)},{"steps",steps}};
        auto bytes=QJsonDocument(root).toJson(QJsonDocument::Compact);
        if(bytes.size()>96LL*1024*1024)return false;
        QSaveFile file(qpath(path));
        return file.open(QIODevice::WriteOnly) &&
            file.write(bytes)==bytes.size() && file.commit();
    }catch(std::exception const&){return false;}
}
void QtStartupTimelineEditor::loadHistory() {
    try {
        QFile file(qpath(historyPath()));
        if(!file.exists())return;
        if(!file.open(QIODevice::ReadOnly)||file.size()>96LL*1024*1024)
            return;
        auto root=QJsonDocument::fromJson(file.readAll()).object();
        if(root.value("version").toInt()!=1 ||
           root.value("saved_sha256").toString().toLatin1()!=source_digest_.toHex())
            return; // external edit invalidates history; never restore stale content
        auto entries=root.value("steps").toArray();
        int cursor=root.value("cursor").toInt(-1);
        if(entries.size()>128 || cursor<0 || cursor>entries.size())return;
        StartupTimelineCommandHistory::Journal journal;
        journal.cursor=std::size_t(cursor);
        for(auto entry:entries) {
            auto step=entry.toObject();
            auto before=step.value("before").toString().toStdString();
            auto after=step.value("after").toString().toStdString();
            // Draft history may contain temporarily invalid Player values,
            // but every checkpoint must be a bounded JSON object.
            if(before.size()>262144u||after.size()>262144u||
               !QJsonDocument::fromJson(QByteArray::fromStdString(before)).isObject()||
               !QJsonDocument::fromJson(QByteArray::fromStdString(after)).isObject())
                return;
            journal.steps.push_back({std::move(before),std::move(after),
                step.value("description").toString().toStdString()});
        }
        command_history_->restore(std::move(journal),compact(manifest_));
        updateCommandButtons();
    }catch(std::exception const&) {
        // Corrupt history is non-authoritative; the saved manifest stays intact.
    }
}
void QtStartupTimelineEditor::updateCommandButtons() {
    if(undo_button_)undo_button_->setEnabled(
        command_history_&&command_history_->canUndo());
    if(redo_button_)redo_button_->setEnabled(
        command_history_&&command_history_->canRedo());
}
void QtStartupTimelineEditor::restoreCommandDocument(
    std::string const& content,QString const& operation) {
    suppress_history_=true;
    manifest_=parse(content);
    dirty_=true;
    refreshAll();
    suppress_history_=false;
    updateCommandButtons();
    setStatus(operation);
}
bool QtStartupTimelineEditor::undoDocument() {
    if(!command_history_||!command_history_->canUndo())return false;
    try {
        auto receipt=command_history_->undo(command_history_->revision());
        restoreCommandDocument(receipt.json,
            "Undo: "+QString::fromStdString(receipt.description));
        return true;
    }catch(std::exception const& ex){setStatus(ex.what(),true);return false;}
}
bool QtStartupTimelineEditor::redoDocument() {
    if(!command_history_||!command_history_->canRedo())return false;
    try {
        auto receipt=command_history_->redo(command_history_->revision());
        restoreCommandDocument(receipt.json,
            "Redo: "+QString::fromStdString(receipt.description));
        return true;
    }catch(std::exception const& ex){setStatus(ex.what(),true);return false;}
}
void QtStartupTimelineEditor::setSnapMs(int milliseconds) {
    snap_ms_=std::clamp(milliseconds,0,1000);
    setStatus(snap_ms_?
        QString("Keyframe snap: %1 ms").arg(snap_ms_):
        QString("Keyframe snapping disabled"));
}
bool QtStartupTimelineEditor::moveKeyframe(
    int logo,int index,int world_ms,bool commit) {
    auto cards=manifest_.value("logos").toArray();
    if(logo<0||logo>=cards.size())return false;
    auto clip=cards[logo].toObject();
    auto keys=clip.value("keyframes").toArray();
    if(index<0||index>=keys.size())return false;
    try {
        auto config=startup_logos::parse_json(compact(manifest_));
        auto const& card=config.cards.at(std::size_t(logo));
        int local=std::clamp(world_ms-int(card.start_ms),0,int(card.duration_ms));
        if(snap_ms_>0)
            local=std::clamp(int(std::lround(double(local)/snap_ms_))*snap_ms_,
                             0,int(card.duration_ms));
        if(index>0)
            local=std::max(local,keys[index-1].toObject().value("time_ms").toInt()+1);
        if(index+1<keys.size())
            local=std::min(local,keys[index+1].toObject().value("time_ms").toInt()-1);
        auto key=keys[index].toObject();
        if(key.value("time_ms").toInt()!=local) {
            key["time_ms"]=local;keys.replace(index,key);
            clip["keyframes"]=keys;cards.replace(logo,clip);
            manifest_["logos"]=cards;
        }
        if(commit) {
            notifyEdited(QString("Retimed keyframe %1 on logo %2 to %3 ms")
                .arg(index).arg(logo).arg(local));
            refreshSelection();
        }
        refreshTimeline();
        updateGpuPreview();
        return true;
    }catch(std::exception const& ex) {
        setStatus(QString("Keyframe drag rejected: %1").arg(ex.what()),true);
        return false;
    }
}
bool QtStartupTimelineEditor::dropAssetReference(
    QString const& reference,int target_logo) {
    auto ref=candidateReference(reference,project_root_,shared_root_);
    if(!isSupported(ref)) {
        setStatus("Expected a VFS YTD@entry or a project/shared NAC asset",true);
        return false;
    }
    auto cards=manifest_.value("logos").toArray();
    int target=target_logo<0?selected_logo_:target_logo;
    if(target<0||target>=cards.size()){
        setStatus("Select an existing logo before assigning an asset",true);
        return false;
    }
    auto clip=cards[target].toObject();
    std::optional<std::uint32_t> requested_track;
    const auto at=ref.lastIndexOf("@track-");
    if(at>0 && startup_logos::safe_audio(ref.left(at).toStdString())) {
        bool ok=false;
        auto id=ref.mid(at+7).toULongLong(&ok);
        if(!ok||id>UINT32_MAX)return false;
        requested_track=std::uint32_t(id);
        ref=ref.left(at); // JSON audio.asset stores .nac, ID separately
    }
    const auto encoded=ref.toUtf8().toStdString();
    if(startup_logos::safe_image(encoded)) {
        clip["path"]=ref;clip.remove("image");
        cards.replace(target,clip);manifest_["logos"]=cards;
    }else if(startup_logos::safe_audio(encoded)) {
        auto cues=clip.value("audio_cues").toArray();
        if(cues.size()+manifest_.value("audio_cues").toArray().size()>=32){
            setStatus("Maximum 32 audio events per startup sequence",true);
            return false;
        }
        std::uint32_t track_id=0;
        try {
            std::vector<nac::TrackInfo> info;
            std::string error;
            auto physical=project_root_/"assets"/fs::u8path(encoded);
            if(!fs::is_regular_file(physical))
                physical=shared_root_/fs::u8path(encoded);
            std::vector<std::uint32_t> ids;
            QStringList names;
            if(fs::is_regular_file(physical) &&
               nac::inspect_file(physical,info,error)) {
                for(auto const& track:info){
                    ids.push_back(track.id);
                    names<<QString::fromStdString(track.name)+
                           QString(" (ID %1)").arg(track.id);
                }
            } else {
                AssetStore store;
                store.mount_project_assets(project_root_,shared_root_);
                auto raw=store.read(encoded);
                if(raw.size()>64u*1024u*1024u)
                    throw std::runtime_error("NAC too large for interactive inspection");
                std::vector<nac::Track> tracks;
                if(!nac::decode(raw,tracks,error))
                    throw std::runtime_error("NAC decode failed: "+error);
                for(auto const& track:tracks){
                    ids.push_back(track.id);
                    names<<QString::fromStdString(track.name)+
                           QString(" (ID %1)").arg(track.id);
                }
            }
            if(ids.empty())throw std::runtime_error("NAC has no audio tracks");
            if(requested_track &&
               std::find(ids.begin(),ids.end(),*requested_track)==ids.end())
                throw std::runtime_error("Selected Content Browser NAC track not present");
            track_id=requested_track.value_or(ids.front());
            if(ids.size()>1 && !requested_track){
                bool ok=false;
                auto chosen=QInputDialog::getItem(this,"Select NAC Track",
                    "Audio dictionary entry:",names,0,false,&ok);
                int index=names.indexOf(chosen);
                if(!ok || index<0)return false;
                track_id=ids[std::size_t(index)];
            }
        }catch(std::exception const& ex){
            setStatus("NAC inspection failed: "+QString::fromUtf8(ex.what()),true);
            return false;
        }
        int length=std::clamp(clip.value("duration_ms").toInt(1100),50,20000);
        cues.append(QJsonObject{{"asset",ref},{"track_id",double(track_id)},
            {"at_ms",0},{"duration_ms",length},
            {"fade_in_ms",0},{"fade_out_ms",std::min(120,length)},
            {"gain",.35}});
        clip["audio_cues"]=cues;
        cards.replace(target,clip);manifest_["logos"]=cards;
    }else return false;
    notifyEdited("Assigned Content Browser asset: "+ref);
    refreshAll();
    return true;
}
bool QtStartupTimelineEditor::eventFilter(QObject* watched,QEvent* event) {
    if(watched==cinema_window_ && event->type()==QEvent::Close) {
        cinema_gpu_.reset();
        return false;
    }
    const bool target=watched==findChild<QWidget*>("startupTimelineCanvas") ||
        (logos_&&watched==logos_->viewport()) ||
        (audio_&&watched==audio_->viewport()) ||
        watched==preview_surface_;
    if(!target)return QDialog::eventFilter(watched,event);
    if(event->type()==QEvent::DragEnter) {
        auto* drag=static_cast<QDragEnterEvent*>(event);
        const auto ref=referenceFrom(drag->mimeData(),project_root_,shared_root_);
        if(isSupported(ref)) {drag->acceptProposedAction();return true;}
        drag->ignore();return true;
    }
    if(event->type()==QEvent::DragMove) {
        auto* drag=static_cast<QDragMoveEvent*>(event);
        const auto ref=referenceFrom(drag->mimeData(),project_root_,shared_root_);
        if(isSupported(ref)) {drag->acceptProposedAction();return true;}
        drag->ignore();return true;
    }
    if(event->type()==QEvent::Drop) {
        auto* drop=static_cast<QDropEvent*>(event);
        auto ref=referenceFrom(drop->mimeData(),project_root_,shared_root_);
        if(!isSupported(ref)){drop->ignore();return true;}
        int target_logo=selected_logo_;
        if(watched==logos_->viewport())
            target_logo=logos_->rowAt(drop->position().toPoint().y());
        if(dropAssetReference(ref,target_logo)){
            drop->acceptProposedAction();return true;
        }
        drop->ignore();return true;
    }
    return QDialog::eventFilter(watched,event);
}
void QtStartupTimelineEditor::releaseCinematicPreview() {
    cinema_gpu_.reset();
    if(cinema_window_) {
        cinema_window_->removeEventFilter(this);
        cinema_window_->close();
        cinema_window_->deleteLater();
        cinema_window_=nullptr;cinema_surface_=nullptr;
    }
}
void QtStartupTimelineEditor::openCinematicPreview() {
#ifdef _WIN32
    if(cinema_window_) {cinema_window_->show();cinema_window_->raise();return;}
    if(!validateForPreview())return;
    auto* window=new QDialog(this,Qt::Window);
    cinema_window_=window;
    window->setObjectName("startupCinematicWindow");
    window->setWindowTitle("NorthStar — Cinematic Startup Preview");
    window->setAttribute(Qt::WA_DeleteOnClose,true);
    window->resize(1500,900);
    window->setMinimumSize(900,550);
    auto* layout=new QVBoxLayout(window);
    layout->addWidget(new QLabel(
        "16:9 native GPU output | Vulkan / D3D12 | Live Timeline Playback",window));
    auto* stage=new QWidget(window);
    stage->setObjectName("startupCinematicGpuSurface");
    stage->setAttribute(Qt::WA_NativeWindow,true);
    stage->setMinimumSize(850,478);
    stage->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    layout->addWidget(stage,1,Qt::AlignHCenter);
    auto* closeButton=new QPushButton("Close Cinematic Preview",window);
    layout->addWidget(closeButton);
    QObject::connect(closeButton,&QPushButton::clicked,window,&QDialog::close);
    cinema_surface_=stage;
    window->installEventFilter(this);
    QObject::connect(window,&QObject::destroyed,this,[this]{
        cinema_gpu_.reset();
        cinema_window_=nullptr;cinema_surface_=nullptr;
    });
    window->show();
    QApplication::processEvents();
    QByteArray requested=provider_choice_->currentIndex()==0?
        QByteArray("vulkan"):QByteArray("d3d12");
    const QByteArray prior=qgetenv("NORTHSTARCPP_RENDER_PROVIDER");
    const bool had=qEnvironmentVariableIsSet("NORTHSTARCPP_RENDER_PROVIDER");
    qputenv("NORTHSTARCPP_RENDER_PROVIDER",requested);
    try {
        cinema_gpu_=std::make_unique<Viewport>(
            reinterpret_cast<HWND>(stage->winId()),false);
        if(had)qputenv("NORTHSTARCPP_RENDER_PROVIDER",prior);
        else qunsetenv("NORTHSTARCPP_RENDER_PROVIDER");
        cinema_gpu_->set_asset_sources(project_root_,{},{},shared_root_);
        previewFrame(*cinema_gpu_);
        setStatus("Cinematic GPU preview: "+
            QString::fromStdString(cinema_gpu_->renderer_provider_name()));
    }catch(std::exception const& ex) {
        if(had)qputenv("NORTHSTARCPP_RENDER_PROVIDER",prior);
        else qunsetenv("NORTHSTARCPP_RENDER_PROVIDER");
        releaseCinematicPreview();
        setStatus(QString("Cinematic GPU preview failed: %1").arg(ex.what()),true);
    }
#else
    setStatus("Native D3D12/Vulkan cinematic preview requires Windows",true);
#endif
}
} // namespace northstarcpp::editor
