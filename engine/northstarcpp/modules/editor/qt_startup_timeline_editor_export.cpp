// Deterministic native GPU + NAC movie export.
#include "qt_startup_timeline_editor.hpp"
#include "window_startup_audio.hpp"
#include "../viewport/viewport.hpp"
#include <northstarcpp/nac.hpp>
#include <QApplication>
#include <QComboBox>
#include <QDataStream>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QInputDialog>
#include <QProcess>
#include <QProgressDialog>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace northstarcpp::editor {
namespace {
constexpr int rate=48000;
void writeSound(QString const& path,startup_logos::Config const& config,
    std::filesystem::path const& project,std::filesystem::path const& shared,
    std::uint32_t duration) {
    AssetManager assets;
    if(std::filesystem::is_directory(shared))assets.mount_directory("",shared,-100);
    if(std::filesystem::is_directory(project/"assets"))
        assets.mount_directory("",project/"assets",100);
    const auto frames=std::size_t(duration)*rate/1000;
    std::vector<float> mix(frames*2,0.f);
    for(auto const& cue:config.audio_cues) {
        if(cue.at_ms>=duration)continue;
        if(assets.size(cue.asset)>16u*1024u*1024u)
            throw std::runtime_error("Oversized NAC export cue");
        std::vector<nac::Track> tracks;
        std::string error;
        if(!nac::decode(assets.read(cue.asset),tracks,error))
            throw std::runtime_error("NAC export decode: "+error);
        auto t=std::find_if(tracks.begin(),tracks.end(),
            [&](auto const& track){return track.id==cue.track_id;});
        if(t==tracks.end()||!t->sample_rate||!t->channels||t->channels>2)
            throw std::runtime_error("Missing or unsupported NAC export track");
        auto sourceFrames=t->samples.size()/t->channels;
        if(!sourceFrames)continue;
        auto start=std::size_t(cue.at_ms)*rate/1000;
        auto count=std::min(frames-start,std::size_t(cue.duration_ms)*rate/1000);
        for(std::size_t i=0;i<count;++i) {
            auto n=std::uint64_t(i)*t->sample_rate;
            auto first=std::size_t(n/rate);
            if(first>=sourceFrames)break;
            auto next=std::min(first+1,sourceFrames-1);
            auto fraction=float(n%rate)/rate;
            auto age=double(i)*1000/rate;
            double fade=1.;
            if(cue.fade_in_ms)fade=std::min(fade,age/cue.fade_in_ms);
            if(cue.fade_out_ms)fade=std::min(fade,
                (cue.duration_ms-age)/cue.fade_out_ms);
            auto gain=cue.gain*std::clamp(fade,0.,1.);
            for(int ch=0;ch<2;++ch) {
                auto c=std::min(ch,int(t->channels)-1);
                float a=t->samples[first*t->channels+c];
                float b=t->samples[next*t->channels+c];
                mix[(start+i)*2+ch]+=float((a+(b-a)*fraction)*gain);
            }
        }
    }
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly))throw std::runtime_error("Cannot write WAV");
    QDataStream out(&file);out.setByteOrder(QDataStream::LittleEndian);
    auto size=quint32(frames*4);
    out.writeRawData("RIFF",4);out<<quint32(36+size);
    out.writeRawData("WAVEfmt ",8);
    out<<quint32(16)<<quint16(1)<<quint16(2)<<quint32(rate)
       <<quint32(rate*4)<<quint16(4)<<quint16(16);
    out.writeRawData("data",4);out<<size;
    for(float sample:mix)
        out<<qint16(std::lround(std::clamp(sample,-32768.f,32767.f)));
    if(out.status()!=QDataStream::Ok||!file.flush())
        throw std::runtime_error("PCM export write failed");
}
}
void QtStartupTimelineEditor::chooseVideoExport() {
    auto executable=QStandardPaths::findExecutable("ffmpeg");
    if(executable.isEmpty()) {
        QDir base(QCoreApplication::applicationDirPath());
        for(int depth=0;depth<7;++depth) {
            auto bundled=base.filePath("Tools/toolbelt/third_party/ffmpeg/bin/ffmpeg.exe");
            if(QFileInfo(bundled).isFile()){executable=bundled;break;}
            if(!base.cdUp())break;
        }
    }
    if(executable.isEmpty()) {
        executable=QFileDialog::getOpenFileName(this,"Select FFmpeg executable",
            QString{},"FFmpeg (ffmpeg.exe ffmpeg)");
        if(executable.isEmpty())return;
    }
    auto destination=QFileDialog::getSaveFileName(this,"Export Startup Timeline",
        "startup.mp4","MPEG-4 Video (*.mp4)");
    if(destination.isEmpty())return;
    if(!destination.endsWith(".mp4",Qt::CaseInsensitive))destination+=".mp4";
    bool ok=false;
    auto size=QInputDialog::getItem(this,"Video resolution","Resolution:",
        {"1280 x 720","1920 x 1080","640 x 360"},0,false,&ok);
    if(!ok)return;
    int width=size.section(' ',0,0).toInt(),height=size.section(' ',-1).toInt();
    int fps=QInputDialog::getInt(this,"Video frame rate","FPS:",30,24,60,1,&ok);
    if(ok)exportVideo(destination,executable,width,height,fps);
}
bool QtStartupTimelineEditor::exportVideo(QString const& destination,
    QString const& ffmpeg,int width,int height,int fps) {
#ifdef _WIN32
    if(!validateForPreview()||!QFileInfo(ffmpeg).isFile()||
       destination.isEmpty()||width<320||width>3840||height<180||height>2160||
       width%2||height%2||fps<24||fps>60)return false;
    const int original=playhead_ms_;
    clock_.stop();scrub_timer_.stop();scrub_stop_timer_.stop();
    audition_audio_.reset();audition_sequence_.reset();
    try {
        auto config=startup_logos::parse_json(
            QJsonDocument(manifest_).toJson(QJsonDocument::Compact).toStdString());
        startup_logos::Sequence seq;seq.configure(config);
        auto duration=seq.total_duration_ms();
        if(!duration||!config.enabled)throw std::runtime_error("Empty or disabled timeline");
        int count=int((std::uint64_t(duration)*fps+999)/1000);
        QTemporaryDir staging;
        if(!staging.isValid())throw std::runtime_error("Cannot create export staging");
        QDialog stage(this);
        stage.setWindowTitle("NorthStar GPU export");
        stage.setWindowModality(Qt::ApplicationModal);
        auto* layout=new QVBoxLayout(&stage);layout->setContentsMargins(0,0,0,0);
        auto* surface=new QWidget(&stage);
        surface->setAttribute(Qt::WA_NativeWindow);
        auto dpr=surface->devicePixelRatioF();
        surface->setFixedSize(int(std::lround(width/dpr)),int(std::lround(height/dpr)));
        layout->addWidget(surface);
        stage.show();QApplication::processEvents();
        auto prior=qgetenv("NORTHSTARCPP_RENDER_PROVIDER");
        bool had=qEnvironmentVariableIsSet("NORTHSTARCPP_RENDER_PROVIDER");
        auto restore=[&]{if(had)qputenv("NORTHSTARCPP_RENDER_PROVIDER",prior);
                         else qunsetenv("NORTHSTARCPP_RENDER_PROVIDER");};
        qputenv("NORTHSTARCPP_RENDER_PROVIDER",
            provider_choice_->currentIndex()==0?"vulkan":"d3d12");
        std::unique_ptr<Viewport> renderer;
        try {renderer=std::make_unique<Viewport>(
                reinterpret_cast<HWND>(surface->winId()),false);}
        catch(...) {restore();throw;}
        restore();
        renderer->set_asset_sources(project_root_,{},{},shared_root_);
        QProgressDialog progress("Rendering native GPU frames...","Cancel",0,count+1,&stage);
        progress.setWindowModality(Qt::ApplicationModal);progress.setMinimumDuration(0);
        for(int frame=0;frame<count;++frame) {
            progress.setValue(frame);
            if(progress.wasCanceled())throw std::runtime_error("Export cancelled");
            playhead_ms_=int(std::uint64_t(frame)*1000/fps);
            if(!previewFrame(*renderer))
                throw std::runtime_error("Native GPU frame rendering failed");
            auto image=captureFrame(*renderer);
            if(image.isNull()||image.width()!=width||image.height()!=height)
                throw std::runtime_error("GPU capture missing or resolution mismatch");
            if(!image.save(staging.filePath(
                QString("frame-%1.png").arg(frame,6,10,QChar('0'))),"PNG"))
                throw std::runtime_error("Frame write failed");
        }
        renderer.reset();
        progress.setLabelText("Mixing NAC and encoding MP4...");
        progress.setValue(count);
        auto wav=staging.filePath("sound.wav");
        writeSound(wav,config,project_root_,shared_root_,
            std::uint32_t((std::uint64_t(count)*1000+fps-1)/fps));
        auto movie=staging.filePath("output.mp4");
        QProcess encoder;
        encoder.start(ffmpeg,{"-nostdin","-hide_banner","-loglevel","error","-y",
            "-framerate",QString::number(fps),"-start_number","0",
            "-i",staging.filePath("frame-%06d.png"),"-i",wav,
            "-c:v","libx264","-pix_fmt","yuv420p","-crf","18",
            "-c:a","aac","-b:a","192k","-movflags","+faststart",movie});
        if(!encoder.waitForStarted(5000))throw std::runtime_error("FFmpeg start failed");
        while(encoder.state()!=QProcess::NotRunning) {
            encoder.waitForFinished(100);QApplication::processEvents();
            if(progress.wasCanceled()) {
                encoder.kill();encoder.waitForFinished();
                throw std::runtime_error("Export cancelled");
            }
        }
        if(encoder.exitStatus()!=QProcess::NormalExit||encoder.exitCode()!=0)
            throw std::runtime_error("FFmpeg encode failed: "+encoder.readAllStandardError().toStdString());
        QFile source(movie);QSaveFile output(destination);
        if(!source.open(QIODevice::ReadOnly)||source.size()==0||
           !output.open(QIODevice::WriteOnly))throw std::runtime_error("Cannot commit movie");
        while(!source.atEnd()) {
            auto chunk=source.read(1024*1024);
            if(chunk.isEmpty()||output.write(chunk)!=chunk.size())
                throw std::runtime_error("Movie copy failed");
        }
        if(!output.commit())throw std::runtime_error("Movie commit failed");
        progress.setValue(count+1);stage.hide();seek(original);
        setStatus(QString("Exported %1 frames, %2 x %3 at %4 fps: %5")
            .arg(count).arg(width).arg(height).arg(fps).arg(destination));
        return true;
    }catch(std::exception const& ex){
        seek(original);
        setStatus("Video export failed: "+QString::fromUtf8(ex.what()),true);
        return false;
    }
#else
    setStatus("Native GPU video export requires Windows",true);return false;
#endif
}
} // namespace northstarcpp::editor
