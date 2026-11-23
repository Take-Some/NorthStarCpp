// Persistent project extension lifecycle with Editor-owned worker.
#include "qt_editor_extension_controller.hpp"
#include "qt_editor_script_bindings.hpp"
#include "editor_vfs_session_manager.hpp"
#include <northstarcpp/script_extension_service.hpp>
#include <northstarcpp/engine_api_script_bridge.hpp>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace northstarcpp::editor {
// Project extensions have their own V8 worker, distinct from the console's
// one-shot ScriptRuntime. The Editor owns this controller even when the
// Script Console dock is hidden or destroyed.
struct QtEditorExtensionController::WorkerState {
    explicit WorkerState(std::shared_ptr<api::EngineApiRegistry> services)
        : registry(std::move(services)) {}
    std::shared_ptr<api::EngineApiRegistry> registry;
    std::unique_ptr<script_extensions::ProjectService> extensions;
};

QtEditorExtensionController::QtEditorExtensionController(
    std::shared_ptr<api::EngineApiRegistry> registry,QObject* parent)
    :QObject(parent),state_(std::make_shared<WorkerState>(std::move(registry))) {
    watcher_=new QFileSystemWatcher(this);
    debounce_=new QTimer(this);
    debounce_->setSingleShot(true);
    debounce_->setInterval(300);
    connect(debounce_,&QTimer::timeout,this,[this] {
        if(auto_reload_)load(authorization_);
    });
    auto reloadOnChange=[this](QString const&) {
        if(!auto_reload_)return;
        if(busy_)reload_pending_=true;
        else debounce_->start();
    };
    connect(watcher_,&QFileSystemWatcher::fileChanged,this,reloadOnChange);
    connect(watcher_,&QFileSystemWatcher::directoryChanged,this,reloadOnChange);
}

QtEditorExtensionController::~QtEditorExtensionController() {
    unload();
    if(thread_.isRunning()) {
        QMetaObject::invokeMethod(worker_,[state=state_] {
            state->extensions.reset();
        },Qt::BlockingQueuedConnection);
        thread_.quit();
        thread_.wait();
    }
}
void QtEditorExtensionController::ensureWorker() {
    if(worker_)return;
    auto* worker=new QObject;
    worker->moveToThread(&thread_);
    connect(&thread_,&QThread::finished,worker,&QObject::deleteLater);
    worker_=worker;
    thread_.setObjectName("NorthStarEditorExtensionWorker");
    thread_.start();
}
void QtEditorExtensionController::publish(QString message) {
    status_=std::move(message);
    if(status_sink_)status_sink_(status_,busy_);
}
void QtEditorExtensionController::clearWatchers() {
    auto files=watcher_->files();
    if(!files.isEmpty())watcher_->removePaths(files);
    auto dirs=watcher_->directories();
    if(!dirs.isEmpty())watcher_->removePaths(dirs);
}
void QtEditorExtensionController::setProjectRoot(QString root) {
    root=QDir::cleanPath(root);
    if(project_root_==root)return;
    unload();
    project_root_=std::move(root);
    publish("Extensions: inactive (project changed)");
}
void QtEditorExtensionController::unload() {
    ++generation_;
    worker_generation_->store(generation_,std::memory_order_release);
    auto_reload_=false;
    busy_=false;
    reload_pending_=false;
    debounce_->stop();
    clearWatchers();
    publish("Extensions: unloaded");
    if(!worker_)return;
    QMetaObject::invokeMethod(worker_,[state=state_] {
        state->extensions.reset();
    },Qt::QueuedConnection);
}
void QtEditorExtensionController::load(Authorization permission) {
    if(busy_) {
        auto const& previous=authorization_;
        bool const changed=
            previous.metadata_read!=permission.metadata_read ||
            previous.entity_write!=permission.entity_write ||
            previous.component_write!=permission.component_write ||
            previous.entity_id!=permission.entity_id ||
            previous.approved_extension!=permission.approved_extension ||
            previous.component_type!=permission.component_type ||
            previous.component_field!=permission.component_field;
        if(!changed){reload_pending_=true;return;}
        unload(); // changed grant revokes any old queued load
    }
    authorization_=std::move(permission);
    if(project_root_.isEmpty() || !QFileInfo(project_root_).isDir()) {
        publish("Extensions: open a project scene first");
        return;
    }
    try {ensureWorker();}
    catch(std::exception const& e) {
        publish("Extensions: "+QString::fromUtf8(e.what()).left(120));
        return;
    }
    busy_=true;
    publish("Extensions: loading...");
    auto const generation=++generation_;
    worker_generation_->store(generation,std::memory_order_release);
    auto const root=std::filesystem::path(project_root_.toStdWString());
    auto const rootKey=root.u8string();
    auto const permissionCopy=authorization_;
    auto const policy=std::string(permissionCopy.metadata_read?"1":"0")+"|"+
        (permissionCopy.entity_write?"1":"0")+"|"+
        (permissionCopy.component_write?"1":"0")+"|"+
        std::to_string(permissionCopy.entity_id)+"|"+
        permissionCopy.approved_extension+"|"+permissionCopy.component_type+
        "|"+permissionCopy.component_field;
    QPointer<QtEditorExtensionController> self(this);
    auto token=worker_generation_;
    QMetaObject::invokeMethod(worker_,[state=state_,self,token,root,rootKey,
        permissionCopy,policy,generation] {
        if(token->load(std::memory_order_acquire)!=generation)return;
        QString status,error;
        QStringList paths;
        std::size_t count=0,audited=0;
        bool index_valid=false;
        try {
            if(!state->extensions) {
                auto binder=[registry=state->registry](
                    ScriptRuntime& runtime,
                    script_extensions::Manifest const& spec) {
                    api::ScriptBridgeScope scope;
                    scope.context=api::ApiContext::editor;
                    scope.allow_editor_reads=spec.editor_metadata_read;
                    scope.allow_entity_writes=spec.editor_entity_write;
                    scope.allow_component_writes=spec.editor_component_write;
                    api::bind_engine_api_registry(runtime,registry,scope);
                    bind_scene_methods(runtime,registry,spec.editor_metadata_read,
                        spec.editor_entity_write,spec.allowed_entity_id);
                    bind_command_methods(runtime,registry,spec.editor_metadata_read,
                        spec.editor_entity_write,spec.allowed_entity_id,
                        spec.editor_component_write,spec.allowed_component_type,
                        spec.allowed_component_field);
                };
                state->extensions=
                    std::make_unique<script_extensions::ProjectService>(binder);
            }
            state->extensions->mount(rootKey,policy,
                EditorVfsSessionManager::instance().acquire_project(root));
            auto specs=read_extension_index(state->extensions->assets(),
                permissionCopy.metadata_read,permissionCopy.entity_write,
                permissionCopy.component_write,permissionCopy.entity_id,
                permissionCopy.component_type,permissionCopy.component_field,
                permissionCopy.approved_extension);
            for(auto const& spec:specs)
                paths.append(QString::fromStdString(spec.entry));
            auto report=state->extensions->reconcile(specs);
            index_valid=true;
            count=report.installed.size();
            audited=report.audit.size();
            status=QString("Extensions: %1 loaded, %2 updated, %3 rejected")
                .arg(count).arg(report.updated).arg(report.rejected.size());
            QStringList failures;
            for(auto const& issue:report.rejected)
                failures.append(QString::fromStdString(issue.id)+": "+
                    QString::fromStdString(issue.error).left(140));
            if(!failures.isEmpty())error=failures.join(" | ").left(420);
        }catch(std::exception const& e) {
            if(state->extensions)state->extensions->revoke();
            error=QString::fromUtf8(e.what()).left(420);
            status="Extensions: manifest/VFS load rejected; all unloaded";
        }catch(...) {
            if(state->extensions)state->extensions->revoke();
            status="Extensions: provider failed; all unloaded";
            error="Unknown extension provider failure";
        }
        if(token->load(std::memory_order_acquire)!=generation) {
            if(state->extensions)state->extensions->revoke();
            return;
        }
        if(self)QMetaObject::invokeMethod(self.data(),
            [self,status=std::move(status),error=std::move(error),
             paths=std::move(paths),rootKey,generation,
             count,audited,index_valid]() mutable {
                if(!self || generation!=self->generation_ ||
                   std::filesystem::path(self->project_root_.toStdWString())
                       .u8string()!=rootKey)return;
                self->busy_=false;
                // A valid index with all extensions disabled must still be
                // watched so enabling an extension re-triggers reconciliation.
                self->auto_reload_=index_valid;
                self->clearWatchers();
                if(self->auto_reload_) {
                    QStringList physicalFiles;
                    QSet<QString> physicalDirs;
                    paths.prepend("scripts/extensions/index.json");
                    for(auto const& path:paths) {
                        for(QString const& base:{
                            self->project_root_,
                            QDir(self->project_root_).filePath("assets")}) {
                            auto candidate=QDir(base).filePath(path);
                            if(QFileInfo(candidate).isFile())
                                physicalFiles.append(candidate);
                            auto const parent=QFileInfo(candidate).absolutePath();
                            if(QFileInfo(parent).isDir())
                                physicalDirs.insert(parent);
                        }
                    }
                    if(!physicalFiles.isEmpty())
                        self->watcher_->addPaths(physicalFiles);
                    if(!physicalDirs.isEmpty())
                        self->watcher_->addPaths(physicalDirs.values());
                }
                self->publish(error.isEmpty()?status:status+" | "+error);
                if(self->report_sink_)try {
                    self->report_sink_(QString(
                        "phase=editor.extensions.reload status=%1 scripts=%2 errors=%3")
                        .arg(error.isEmpty()?"PASS":"WARN")
                        .arg(paths.size()).arg(error.isEmpty()?0:1)+
                        QString(" audited=%1").arg(audited));
                }catch(...) {}
                if(self->reload_pending_ && self->auto_reload_) {
                    self->reload_pending_=false;
                    self->debounce_->start();
                }
            },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
void QtEditorExtensionController::emitEvent(
    QString event,QString jsonPayload) {
    if(!worker_ || event.size()>96 || jsonPayload.toUtf8().size()>65536)
        return;
    auto name=event.toUtf8().toStdString();
    auto payload=jsonPayload.toUtf8().toStdString();
    QPointer<QtEditorExtensionController> self(this);
    auto const generation=generation_;
    auto token=worker_generation_;
    QMetaObject::invokeMethod(worker_,
        [state=state_,self,token,generation,
         name=std::move(name),payload=std::move(payload)] {
            if(token->load(std::memory_order_acquire)!=generation ||
               !state->extensions)return;
            std::size_t failed=0;
            try {
                for(auto const& result:state->extensions->dispatchEvent(name,payload))
                    if(!result.delivered)++failed;
            }catch(...) {++failed;}
            if(failed && self)QMetaObject::invokeMethod(self.data(),
                [self,failed,name] {
                    if(!self || !self->report_sink_)return;
                    try {self->report_sink_(QString(
                        "phase=editor.extensions.event status=WARN "
                        "event=%1 failed_handlers=%2")
                        .arg(QString::fromStdString(name)).arg(failed));
                    }catch(...) {}
                },Qt::QueuedConnection);
        },Qt::QueuedConnection);
}


} // namespace northstarcpp::editor
