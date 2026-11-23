// Editor-owned extension controller: V8 worker, project VFS, watcher and grants.
// Independent of Script Console UI, created by the Editor window.
#pragma once
#include <northstarcpp/engine_api_registry.hpp>
#include <QObject>
#include <QThread>
#include <QString>
#include <cstdint>
#include <atomic>
#include <functional>
#include <memory>
#include <string>

class QFileSystemWatcher;
class QTimer;
namespace northstarcpp::editor {
class QtEditorExtensionController final:public QObject {
public:
    struct Authorization {
        bool metadata_read=false;
        bool entity_write=false;
        bool component_write=false;
        std::uint64_t entity_id=0;
        std::string approved_extension,component_type,component_field;
    };
    explicit QtEditorExtensionController(
        std::shared_ptr<api::EngineApiRegistry> registry,QObject* parent=nullptr);
    ~QtEditorExtensionController() override;
    void setProjectRoot(QString path);
    void load(Authorization authorization);
    void unload();
    void emitEvent(QString event,QString jsonPayload);
    bool busy() const noexcept {return busy_;}
    bool workerStarted() const noexcept {return thread_.isRunning();}
    QString status() const {return status_;}
    void setStatusSink(std::function<void(QString const&,bool)> callback) {
        status_sink_=std::move(callback);
    }
    void setReportSink(std::function<void(QString const&)> callback) {
        report_sink_=std::move(callback);
    }
private:
    struct WorkerState;
    std::shared_ptr<WorkerState> state_;
    QThread thread_;
    QObject* worker_{};
    QFileSystemWatcher* watcher_{};
    QTimer* debounce_{};
    QString project_root_,status_="Extensions: inactive (opt-in)";
    Authorization authorization_;
    bool busy_=false,reload_pending_=false,auto_reload_=false;
    std::uint64_t generation_=0;
    std::shared_ptr<std::atomic<std::uint64_t>> worker_generation_ =
        std::make_shared<std::atomic<std::uint64_t>>(0);
    std::function<void(QString const&,bool)> status_sink_;
    std::function<void(QString const&)> report_sink_;
    void ensureWorker();
    void publish(QString status);
    void clearWatchers();
};
} // namespace northstarcpp::editor
