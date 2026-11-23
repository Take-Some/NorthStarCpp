// NorthStar Editor Script Console: isolated, opt-in editor metadata reads.
#pragma once
#include <northstarcpp/engine_api_registry.hpp>
#include <QWidget>
#include <QThread>
#include <memory>
#include <functional>

class QPlainTextEdit;
class QLineEdit;
class QTreeWidget;
class QLabel;
class QCheckBox;
class QPushButton;
class QObject;
class QFileSystemWatcher;
class QTimer;

namespace northstarcpp::editor {
// The widget owns only the interactive REPL thread. Persistent mods run on
// an Editor-owned extension controller and survive closing the console.
class QtEditorExtensionController;
class QtEditorScriptConsole final : public QWidget {
    Q_OBJECT
public:
    explicit QtEditorScriptConsole(
        std::shared_ptr<api::EngineApiRegistry> registry,QWidget* parent=nullptr,
        QtEditorExtensionController* extensions=nullptr);
    ~QtEditorScriptConsole() override;
    void executeSource(QString source);
    void resetContext();
    // VFS-backed project mods run in separate persistent V8 contexts.
    void setProjectRoot(QString projectRoot);
    void loadProjectExtensions();
    void unloadProjectExtensions();
    void emitExtensionEvent(QString name,QString jsonPayload);
    bool extensionBusy() const noexcept;
    QString extensionStatusText() const;
    using ReportSink=std::function<void(QString const&)>;
    void setReportSink(ReportSink sink) {report_sink_=std::move(sink);}
    bool busy() const noexcept {return busy_;}
    bool workerStarted() const noexcept;
    QTreeWidget* results() const noexcept {return results_;}
    QString statusText() const;
private:
    struct WorkerState;
    std::shared_ptr<WorkerState> state_;
    QThread thread_;
    QObject* worker_{};
    QtEditorExtensionController* extensionController_{};
    QPlainTextEdit* editor_{};
    QTreeWidget* results_{};
    QLabel* status_{};
    QCheckBox* allowReads_{};
    QCheckBox* allowSceneEdit_{};
    QCheckBox* allowComponentEdit_{};
    QLineEdit* editEntityId_{};
    QLineEdit* allowedComponentType_{};
    QLineEdit* allowedComponentField_{};
    QPushButton* run_{};
    QPushButton* reset_{};
    QCheckBox* extensionWrites_{};
    QLineEdit* extensionWriteId_{};
    QPushButton* extensionLoad_{};
    QPushButton* extensionUnload_{};
    QLabel* extensionStatus_{};
    bool busy_=false;
    quint64 generation_=0;
    QString lastJson_;
    ReportSink report_sink_{};
    quint64 currentSourceBytes_=0;
    void ensureWorkerStarted();
    void displayResult(QString json,QString error,quint64 durationUs,
                       quint64 executionId,QString provider);
};
}
