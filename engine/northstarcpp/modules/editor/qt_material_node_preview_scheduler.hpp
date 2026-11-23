// Isolated native GPU expression thumbnail scheduler.
#pragma once
#include "qt_material_gpu_thumbnail_atlas.hpp"
#include <QCache>
#include <QImage>
#include <QFileSystemWatcher>
#include <filesystem>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QTimer>
#include <functional>
#include <optional>
class QLabel;
class QToolButton;
namespace northstarcpp::editor {
class MaterialGraphEditor;
class MaterialGpuPreview;
class MaterialNodeGpuPreviewScheduler final : public QObject {
public:
    using Factory=std::function<QJsonObject()>;
    MaterialNodeGpuPreviewScheduler(MaterialGraphEditor*,MaterialGpuPreview*,
        QToolButton*,QLabel*,Factory,QObject*,bool automatic=true,
        std::function<void()> restore={},
        std::filesystem::path sourceRoot={});
    void requestUpdate(bool purgeCache=false);
    void cancel();
    int renderedCount() const noexcept {return rendered_;}
    int cacheHitCount() const noexcept {return hits_;}
    int failedCount() const noexcept {return failures_;}
    bool active() const noexcept {return preparing_ || current_.has_value() || !pending_.isEmpty();}
private:
    struct Job {
        QString node;
        QString key;
        QJsonObject material;
        unsigned epoch=0;
    };
    void prepare();
    void refreshSources();
    void dispatch();
    void onFrame();
    void pollReadback();
    void onTimeout();
    void complete(QImage image={});
    void finish(QString const& message);
    void progress();
    QString fingerprint(QJsonObject const&,QJsonObject const&) const;
    QPointer<MaterialGraphEditor> graph_;
    QPointer<MaterialGpuPreview> gpu_;
    QPointer<QToolButton> button_;
    QPointer<QLabel> status_;
    Factory descriptor_;
    std::function<void()> restore_;
    QTimer debounce_,deadline_,readbackPoll_;
    bool readbackPending_=false;
    QFileSystemWatcher sourceWatch_;
    std::filesystem::path sourceRoot_;
    QCache<QString,QImage> cache_{24*1024*1024};
    std::unique_ptr<MaterialGpuThumbnailAtlas> atlas_;
    QQueue<Job> pending_;
    std::optional<Job> current_;
    quint64 expectedRevision_=0;
    unsigned epoch_=0;
    int requested_=0,rendered_=0,hits_=0,failures_=0;
    bool preparing_=false,automatic_=true;
};
} // namespace northstarcpp::editor
