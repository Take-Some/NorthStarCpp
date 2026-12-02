// Native Qt Startup Timeline authoring and player-provider GPU preview.
#pragma once
#include <QDialog>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QJsonArray>
#include <QByteArray>
#include <QTimer>
#include <QVector>
#include <QPointer>
#include <northstarcpp/engine_api_registry.hpp>
#include <northstarcpp/editor_startup_timeline_commands_api.hpp>
#include <filesystem>
#include <memory>
class QImage;
class QTableWidget;
class QLabel;
class QSlider;
class QComboBox;
class QWidget;
class QPushButton;
namespace northstarcpp {class Viewport;}
namespace northstarcpp::startup_logos {class Sequence; class AudioPlayback;}
namespace northstarcpp::editor {
class StartupTimelineCanvas;
class QtStartupTimelineEditor final : public QDialog {
public:
    explicit QtStartupTimelineEditor(QWidget* parent,
        std::filesystem::path project_root,
        std::filesystem::path shared_assets,
        std::shared_ptr<api::EngineApiRegistry> registry={});
    ~QtStartupTimelineEditor() override;
    void loadFile(std::filesystem::path const& path);
    bool saveFile();
    bool validateDocument(QString* diagnostic=nullptr) const;
    void seek(int ms);
    // Read back an actual completed Vulkan/D3D12 framebuffer, not QWidget::grab.
    QImage captureGpuPreview();
    int playheadMs() const noexcept {return playhead_ms_;}
    int logoCount() const {return manifest_.value("logos").toArray().size();}
    std::filesystem::path activeFile() const {return file_;}
    QJsonObject document() const {return manifest_;}
    void setDocument(QJsonObject value);
    bool undoDocument();
    bool redoDocument();
    bool moveKeyframe(int logo,int index,int local_ms,bool commit=true);
    bool dropAssetReference(QString const& reference,int target_logo=-1);
    void openCinematicPreview();
    bool exportVideo(QString const& destination,QString const& ffmpeg,
                     int width=1280,int height=720,int fps=30);
    void chooseVideoExport();
    void setSnapMs(int milliseconds);
    int snapMs() const noexcept {return snap_ms_;}
    std::uint64_t commandRevision() const noexcept {
        return command_history_?command_history_->revision():0;
    }
protected:
    bool eventFilter(QObject* watched,QEvent* event) override;
private:
    void buildUi();
    void refreshAll(bool keepSelection=true);
    void refreshSelection();
    void refreshTimeline();
    void applyLogoCell(int row,int column);
    void applyKeyCell(int row,int column);
    void applyAudioCell(int row,int column);
    void addLogo();
    void removeLogo();
    void moveLogo(int delta);
    void addKeyframe(int ms=-1);
    void removeKeyframe();
    void addAudioCue();
    void removeAudioCue();
    void saveAs();
    void togglePlayback();
    void updatePlayback();
    void scrubAudition(int ms);
    void auditionScrub();
    void startGpuPreview();
    void updateGpuPreview();
    void clearPreview();
    bool validateForPreview();
    void notifyEdited(QString const& why);
    void setStatus(QString const& value,bool warning=false);
    void loadWaveform();
    std::filesystem::path assetsRoot() const;
    void restoreCommandDocument(std::string const& data,QString const& what);
    void updateCommandButtons();
    bool persistHistory();
    void loadHistory();
    std::filesystem::path historyPath() const;
    bool previewFrame(Viewport& renderer);
    QImage captureFrame(Viewport& renderer);
    void releaseCinematicPreview();
    std::filesystem::path project_root_,shared_root_,file_;
    QByteArray source_digest_;
    QJsonObject manifest_;
    QVector<int> waveform_;
    int waveform_step_ms_=20;
    StartupTimelineCanvas* canvas_{};
    QTableWidget *logos_{},*keys_{},*audio_{};
    QLabel *status_{},*position_{},*provider_{};
    QSlider* scrub_{};
    QComboBox* provider_choice_{};
    QWidget* preview_surface_{};
    QPointer<QDialog> cinema_window_;
    QWidget* cinema_surface_{};
    std::unique_ptr<Viewport> cinema_gpu_;
    QPushButton *undo_button_{},*redo_button_{};
    std::shared_ptr<api::EngineApiRegistry> registry_;
    api::EngineApiRegistry::Lease command_api_lease_;
    std::shared_ptr<StartupTimelineCommandHistory> command_history_;
    int snap_ms_=25;
    bool suppress_history_=false;
    std::unique_ptr<Viewport> gpu_;
    std::unique_ptr<startup_logos::Sequence> audition_sequence_;
    std::unique_ptr<startup_logos::AudioPlayback> audition_audio_;
    QTimer clock_,scrub_timer_,scrub_stop_timer_;
    int playback_origin_ms_=0;
    QElapsedTimer elapsed_;
    int playhead_ms_=0,selected_logo_=0;
    bool updating_=false,dirty_=false;
};
void openStartupTimelineEditor(QWidget* parent,
    std::filesystem::path const& project_root,
    std::filesystem::path const& shared_assets,
    std::shared_ptr<api::EngineApiRegistry> registry={});
} // namespace northstarcpp::editor
