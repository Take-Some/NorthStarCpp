// NorthStar Material GPU preview — reuses the active engine.render provider.
#pragma once
#include <northstarcpp/scene.hpp>
#include <QJsonObject>
#include <QHash>
#include <QByteArray>
#include <QTemporaryDir>
#include <QWidget>
#include <filesystem>
#include <vector>

class QLabel;
class QTimer;
class QComboBox;
class QCheckBox;
class QPushButton;
class QFileSystemWatcher;

namespace northstarcpp::editor {
class QtEditorViewport;

class MaterialGpuPreview final : public QWidget {
    Q_OBJECT
public:
    explicit MaterialGpuPreview(std::filesystem::path contentRoot,
                                QWidget* parent=nullptr);
    void start();
    void setMaterial(QJsonObject descriptor);
    // Dedicated thumbnail GPU context: bypasses the 250 ms edit debounce.
    void setNodePreviewWorkerMode(bool enabled);
    bool gpuActive() const;
    // Native GPU swapchain readback. Never fabricate graph thumbnails.
    QImage captureGpuNodePreview();
    bool beginGpuNodeReadback();
    QImage pollGpuNodeReadback();
    QString diagnostic() const;
    // Deterministic QA path: material is validated and staged but not rendered.
    bool stageForTest(QJsonObject descriptor,QString* reason=nullptr);
signals:
    void shaderDiagnostic(QString message);
    // Emitted only after a real GPU draw for the latest staged material.
    void gpuFrameRendered();
private:
    struct PreflightOutcome {
        QString diagnostic;
        qint64 compileNanoseconds=0;
    };
    bool stage(QJsonObject const& descriptor,QString* reason);
    void updatePreview();
    void refreshFunctionWatchers();
    void applyPreflight(QJsonObject const& descriptor,QString const& error);
    void setMesh(int index);
    void setGrid(bool enabled);
    std::filesystem::path contentRoot_;
    QTemporaryDir scratch_;
    northstarcpp::Scene scene_;
    QtEditorViewport* viewport_{};
    QTimer* throttle_{};
    QFileSystemWatcher* functionWatcher_{};
    QLabel* status_{};
    QLabel* preflightStats_{};
    QLabel* gpuHardwareStats_{};
    QLabel* gpuBenchmarkStats_{};
    QPushButton* gpuBenchmarkButton_{};
    QTimer* gpuBenchmarkTimer_{};
    quint64 gpuBenchmarkRevision_=0;
    int gpuBenchmarkFrames_=0;
    std::vector<double> benchmarkFrameMs_;
    std::vector<double> benchmarkOpaqueMs_;
    std::vector<double> benchmarkDeferredMs_;
    QComboBox* mesh_{};
    QCheckBox* grid_{};
    QJsonObject pending_;
    bool started_=false;
    quint64 revision_=0;
    bool preflightInFlight_=false;
    quint64 preflightBuilds_=0;
    quint64 preflightCacheHits_=0;
    QHash<QByteArray,QString> preflightCache_;
};
} // namespace northstarcpp::editor
