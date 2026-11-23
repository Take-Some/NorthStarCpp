#include "qt_editor_script_console.hpp"
#include "qt_editor_extension_controller.hpp"
#include "qt_editor_script_bindings.hpp"
#include <atomic>
#include "qt_editor_window.hpp"
#include "editor_vfs_session_manager.hpp"
#include <northstarcpp/script_extension_service.hpp>
#include <QDockWidget>
#include <QMenu>
#include <QAction>
#include <northstarcpp/engine_api_script_bridge.hpp>
#include <northstarcpp/scripting.hpp>
#include <northstarcpp/editor_scene_api.hpp>
#include <northstarcpp/editor_commands_api.hpp>
#include <QCheckBox>
#include <QClipboard>
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <utility>
#include <filesystem>
#include <unordered_set>

namespace northstarcpp::editor {
struct QtEditorScriptConsole::WorkerState {
    explicit WorkerState(std::shared_ptr<api::EngineApiRegistry> host)
        : registry(std::move(host)) {}
    std::shared_ptr<api::EngineApiRegistry> registry;
    api::EngineApiRegistry::Lease discovery;
    std::unique_ptr<ScriptRuntime> runtime;
    bool editor_reads=false;
    bool scene_write=false;
    std::uint64_t write_entity_id=0;
    bool component_write=false;
    std::string allowed_component_type;
    std::string allowed_component_field;
};

namespace {
QString type_name(QJsonValue const& value) {
    switch(value.type()) {
        case QJsonValue::Object:return "object";
        case QJsonValue::Array:return "array";
        case QJsonValue::String:return "string";
        case QJsonValue::Double:return "number";
        case QJsonValue::Bool:return "boolean";
        case QJsonValue::Null:return "null";
        case QJsonValue::Undefined:return "undefined";
    }
    return "unknown";
}
QString scalar_text(QJsonValue const& value) {
    if(value.isString())return value.toString().left(2000);
    if(value.isDouble())return QString::number(value.toDouble(),'g',16);
    if(value.isBool())return value.toBool()?"true":"false";
    if(value.isNull())return "null";
    if(value.isArray())return QString("%1 entries").arg(value.toArray().size());
    if(value.isObject())return QString("%1 properties").arg(value.toObject().size());
    return {};
}
// Bounded, read-only tree presentation. Large/nested JSON values cannot
// monopolize the editor's GUI thread or create unbounded Qt widgets.
void append_json(QTreeWidgetItem* parent,QString key,QJsonValue const& value,
                 int depth,int& remaining) {
    if(remaining<=0)return;
    --remaining;
    auto* item=new QTreeWidgetItem(parent,{
        key,scalar_text(value),type_name(value),"script.result"});
    if(depth>=12) {
        if(value.isArray() || value.isObject())
            new QTreeWidgetItem(item,{"…","Nested preview depth limit","notice",""});
        return;
    }
    if(value.isObject()) {
        auto const object=value.toObject();
        for(auto it=object.begin();it!=object.end() && remaining>0;++it)
            append_json(item,it.key(),it.value(),depth+1,remaining);
    }else if(value.isArray()) {
        auto const array=value.toArray();
        for(int index=0;index<array.size() && remaining>0;++index)
            append_json(item,QString("[%1]").arg(index),array.at(index),
                        depth+1,remaining);
    }
}
} // namespace

QtEditorScriptConsole::QtEditorScriptConsole(
    std::shared_ptr<api::EngineApiRegistry> registry,QWidget* parent,
    QtEditorExtensionController* extensions)
    : QWidget(parent),state_(std::make_shared<WorkerState>(std::move(registry))),
      extensionController_(extensions?extensions:
          new QtEditorExtensionController(state_->registry,this)) {
    setObjectName("editorScriptConsole");
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(6,6,6,6);
    auto* controls=new QHBoxLayout;
    run_=new QPushButton("Run",this);
    run_->setObjectName("editorScriptRun");
    reset_=new QPushButton("Reset Context",this);
    reset_->setObjectName("editorScriptReset");
    auto* clear=new QPushButton("Clear Results",this);
    clear->setObjectName("editorScriptClear");
    auto* copy=new QPushButton("Copy JSON",this);
    copy->setObjectName("editorScriptCopyJson");
    allowReads_=new QCheckBox("Allow editor metadata reads",this);
    allowReads_->setObjectName("editorScriptAllowReads");
    allowReads_->setChecked(false);
    allowReads_->setToolTip(
        "Read-only catalog and component schemas. No scene mutation, filesystem "
        "or plugin loader access. Changes reset the isolated script context.");
    controls->addWidget(run_);
    controls->addWidget(reset_);
    controls->addWidget(clear);
    controls->addWidget(copy);
    controls->addWidget(allowReads_);
    controls->addStretch();
    layout->addLayout(controls);
    auto* scenePermissions=new QHBoxLayout;
    allowSceneEdit_=new QCheckBox("Allow commands on one scene object",this);
    allowSceneEdit_->setObjectName("editorScriptAllowSceneEdit");
    allowSceneEdit_->setToolTip("Requires metadata grant and one explicit stable entity ID");
    editEntityId_=new QLineEdit(this);
    editEntityId_->setObjectName("editorScriptAllowedEntityId");
    editEntityId_->setPlaceholderText("Allowed scene object ID (decimal)");
    editEntityId_->setMaximumWidth(260);
    editEntityId_->setMaxLength(20);
    scenePermissions->addWidget(allowSceneEdit_);
    scenePermissions->addWidget(editEntityId_);
    scenePermissions->addStretch();
    layout->addLayout(scenePermissions);
    // Explicit resource-scoped component write permission. The entity ID
    // above is still required; this grant additionally pins schema type
    // and one exact field label. Never permit arbitrary binary writes.
    auto* componentPermissions=new QHBoxLayout;
    allowComponentEdit_=new QCheckBox("Allow one component field",this);
    allowComponentEdit_->setObjectName("editorScriptAllowComponentField");
    allowComponentEdit_->setChecked(false);
    allowComponentEdit_->setToolTip(
        "Also requires scene-write grant and one exact component type and field");
    allowedComponentType_=new QLineEdit(this);
    allowedComponentType_->setObjectName("editorScriptAllowedComponentType");
    allowedComponentType_->setPlaceholderText("Registered component type ID");
    allowedComponentType_->setMaxLength(128);
    allowedComponentField_=new QLineEdit(this);
    allowedComponentField_->setObjectName("editorScriptAllowedComponentField");
    allowedComponentField_->setPlaceholderText("Exact reflection field label");
    allowedComponentField_->setMaxLength(128);
    componentPermissions->addWidget(allowComponentEdit_);
    componentPermissions->addWidget(allowedComponentType_);
    componentPermissions->addWidget(allowedComponentField_);
    layout->addLayout(componentPermissions);

    auto* extensionControls=new QHBoxLayout;
    extensionWrites_=new QCheckBox("Allow scoped writes by extensions",this);
    extensionWrites_->setObjectName("editorExtensionAllowWrites");
    extensionWrites_->setChecked(false);
    extensionWrites_->setToolTip(
        "Separate opt-in: manifests must request editor.entity.write and "
        "the editor's exact scene-object grant must also be active.");
    extensionWriteId_=new QLineEdit(this);
    extensionWriteId_->setObjectName("editorExtensionAuthorizedId");
    extensionWriteId_->setPlaceholderText("Approved mod ID for writes");
    extensionWriteId_->setToolTip(
        "Only this exact extension identity may receive editor.entity.write. "
        "The grant is further restricted to the allowed scene actor.");
    extensionWriteId_->setMaxLength(64);
    extensionWriteId_->setMaximumWidth(205);
    extensionLoad_=new QPushButton("Load / Reload Project Extensions",this);
    extensionLoad_->setObjectName("editorExtensionLoad");
    extensionLoad_->setToolTip(
        "Explicitly load project VFS scripts/extensions/index.json. "
        "Default read-only. Opt-in scoped writes require manifest permission "
        "and a separate explicit user grant. Each mod has its own V8 realm.");
    extensionUnload_=new QPushButton("Unload Extensions",this);
    extensionUnload_->setObjectName("editorExtensionUnload");
    extensionStatus_=new QLabel("Extensions: inactive (opt-in)",this);
    extensionStatus_->setObjectName("editorExtensionStatus");
    extensionControls->addWidget(extensionWrites_);
    extensionControls->addWidget(extensionWriteId_);
    extensionControls->addWidget(extensionLoad_);
    extensionControls->addWidget(extensionUnload_);
    extensionControls->addWidget(extensionStatus_,1);
    layout->addLayout(extensionControls);
    connect(extensionLoad_,&QPushButton::clicked,this,[this] {
        loadProjectExtensions();
    });
    connect(extensionUnload_,&QPushButton::clicked,this,[this] {
        unloadProjectExtensions();
    });
    QPointer<QtEditorScriptConsole> console(this);
    extensionController_->setStatusSink([console](QString const& value,bool busy) {
        if(!console)return;
        console->extensionStatus_->setText(value);
        console->extensionLoad_->setEnabled(!busy);
    });
    extensionController_->setReportSink([console](QString const& message) {
        if(console && console->report_sink_)
            try {console->report_sink_(message);}catch(...) {}
    });

    auto* splitter=new QSplitter(Qt::Vertical,this);
    editor_=new QPlainTextEdit(splitter);
    editor_->setObjectName("editorScriptSource");
    editor_->setPlaceholderText("JavaScript expression — runs in isolated Editor ScriptRuntime");
    editor_->setPlainText("engine.registry.listServices()");
    editor_->setTabStopDistance(28);
    results_=new QTreeWidget(splitter);
    results_->setObjectName("editorScriptResults");
    results_->setColumnCount(4);
    results_->setHeaderLabels({"Property","Value","Type","Origin"});
    results_->setAlternatingRowColors(true);
    results_->header()->setStretchLastSection(false);
    results_->header()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    results_->header()->setSectionResizeMode(1,QHeaderView::Stretch);
    results_->header()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
    results_->header()->setSectionResizeMode(3,QHeaderView::ResizeToContents);
    splitter->addWidget(editor_);
    splitter->addWidget(results_);
    splitter->setSizes({180,240});
    layout->addWidget(splitter,1);
    status_=new QLabel("Ready | isolated Editor ScriptRuntime | reads: denied",this);
    status_->setObjectName("editorScriptStatus");
    layout->addWidget(status_);

    connect(run_,&QPushButton::clicked,this,[this] {
        executeSource(editor_->toPlainText());
    });
    connect(reset_,&QPushButton::clicked,this,[this]{resetContext();});
    connect(clear,&QPushButton::clicked,this,[this]{
        results_->clear();lastJson_.clear();
    });
    connect(copy,&QPushButton::clicked,this,[this] {
        if(!lastJson_.isEmpty())QGuiApplication::clipboard()->setText(lastJson_);
    });
    connect(allowSceneEdit_,&QCheckBox::toggled,this,[this](bool granted) {
        status_->setText(granted?
            "Command grant requested: set actor ID and enable metadata reads":
            "Scene write permission revoked; next run uses new context");
        if(report_sink_)try {
            report_sink_(QString(
                "phase=permission.change status=PASS capability=editor.scene.rename "
                "granted=%1 entity_scoped=true").arg(granted?"true":"false"));
        }catch(...) {}
    });
    connect(allowComponentEdit_,&QCheckBox::toggled,this,[this](bool granted) {
        status_->setText(granted?
            "Component field grant requested; specify exact schema and field":
            "Component field permission revoked; new V8 context on next run");
        if(report_sink_)try {
            report_sink_(QString("phase=permission.change status=PASS "
                                 "capability=editor.component.field.write granted=%1")
                         .arg(granted?"true":"false"));
        }catch(...) {}
    });
    connect(allowReads_,&QCheckBox::toggled,this,[this](bool granted) {
        if(!granted)unloadProjectExtensions(); // revoke existing mod realms
        status_->setText(granted?
            "Editor metadata grant enabled for next execution (read-only)":
            "Editor metadata grant revoked; isolated context resets on next run");
        if(report_sink_)try {
            report_sink_(QString("phase=permission.change status=PASS "
                                 "capability=editor.metadata.read granted=%1")
                         .arg(granted?"true":"false"));
        }catch(...){} // diagnostics cannot interrupt UI permission changes
    });
    // Any change to the approved resource scope revokes existing mod
    // realms immediately. A new explicit Load is needed to elevate rights.
    connect(extensionWrites_,&QCheckBox::toggled,this,
            [this](bool){unloadProjectExtensions();});
    connect(extensionWriteId_,&QLineEdit::textChanged,this,
            [this](QString const&){unloadProjectExtensions();});
    connect(allowSceneEdit_,&QCheckBox::toggled,this,
            [this](bool){unloadProjectExtensions();});
    connect(allowComponentEdit_,&QCheckBox::toggled,this,
            [this](bool){unloadProjectExtensions();});
    connect(editEntityId_,&QLineEdit::textChanged,this,
            [this](QString const&){unloadProjectExtensions();});
    connect(allowedComponentType_,&QLineEdit::textChanged,this,
            [this](QString const&){unloadProjectExtensions();});
    connect(allowedComponentField_,&QLineEdit::textChanged,this,
            [this](QString const&){unloadProjectExtensions();});
    // Script V8 worker is deliberately lazy. Window startup must not depend
    // on V8 initialization, thread creation or an optional script provider.
}

void QtEditorScriptConsole::ensureWorkerStarted() {
    if(worker_)return;
    auto* worker=new QObject;
    worker->moveToThread(&thread_);
    connect(&thread_,&QThread::finished,worker,&QObject::deleteLater);
    worker_=worker;
    thread_.setObjectName("NorthStarEditorScriptWorker");
    thread_.start();
}

QtEditorScriptConsole::~QtEditorScriptConsole() {
    if(extensionController_) {
        extensionController_->setStatusSink({});
        extensionController_->setReportSink({});
    }
    if(thread_.isRunning()) {
        QMetaObject::invokeMethod(worker_,[state=state_] {
            state->runtime.reset();
            state->discovery.reset();
        },Qt::BlockingQueuedConnection);
        thread_.quit();
        thread_.wait();
    }
}
QString QtEditorScriptConsole::statusText() const {return status_->text();}
QString QtEditorScriptConsole::extensionStatusText() const {
    return extensionController_->status();
}
bool QtEditorScriptConsole::extensionBusy() const noexcept {
    return extensionController_->busy();
}
bool QtEditorScriptConsole::workerStarted() const noexcept {
    return thread_.isRunning() || extensionController_->workerStarted();
}
void QtEditorScriptConsole::setProjectRoot(QString root) {
    extensionController_->setProjectRoot(std::move(root));
}
void QtEditorScriptConsole::unloadProjectExtensions() {
    extensionController_->unload();
}
void QtEditorScriptConsole::loadProjectExtensions() {
    QtEditorExtensionController::Authorization permission;
    permission.metadata_read=allowReads_->isChecked();
    bool idOk=false;
    auto const allowedId=editEntityId_->text().trimmed().toULongLong(&idOk,10);
    permission.approved_extension=extensionWriteId_->text().trimmed()
        .toUtf8().toStdString();
    permission.entity_write=extensionWrites_->isChecked() &&
        allowSceneEdit_->isChecked() && permission.metadata_read && idOk &&
        allowedId!=0 && !permission.approved_extension.empty();
    permission.component_write=permission.entity_write &&
        allowComponentEdit_->isChecked();
    permission.entity_id=permission.entity_write?allowedId:0;
    permission.component_type=allowedComponentType_->text().trimmed()
        .toUtf8().toStdString();
    permission.component_field=allowedComponentField_->text().trimmed()
        .toUtf8().toStdString();
    extensionController_->load(std::move(permission));
}
void QtEditorScriptConsole::emitExtensionEvent(QString event,QString jsonPayload) {
    extensionController_->emitEvent(std::move(event),std::move(jsonPayload));
}

void QtEditorScriptConsole::executeSource(QString source) {
    if(busy_)return;
    auto const utf8=source.toUtf8();
    if(utf8.isEmpty() || utf8.size()>65536) {
        status_->setText("Source must be 1–65536 UTF-8 bytes");
        return;
    }
    bool const grant=allowReads_->isChecked();
    bool const allowWrite=allowSceneEdit_->isChecked();
    bool idOk=false;
    auto const allowedEntity=editEntityId_->text().trimmed().toULongLong(&idOk,10);
    if(allowWrite && (!grant || !idOk || !allowedEntity)) {
        status_->setText(
            "Scene commands require metadata grant and valid stable object ID");
        return;
    }
    bool const componentWrite=allowComponentEdit_->isChecked();
    auto const componentType=allowedComponentType_->text().trimmed();
    auto const componentField=allowedComponentField_->text().trimmed();
    if(componentWrite &&
       (!allowWrite || !grant || componentType.isEmpty() ||
        componentField.isEmpty() || componentType.size()>128 ||
        componentField.size()>128)) {
        status_->setText(
            "Component field write needs scene grant, type ID and exact field");
        return;
    }
    try {ensureWorkerStarted();}
    catch(std::exception const& e) {
        status_->setText(QString("Script worker unavailable: ")+e.what());
        return;
    }
    busy_=true;
    run_->setEnabled(false);
    reset_->setEnabled(false);
    allowSceneEdit_->setEnabled(false);
    editEntityId_->setEnabled(false);
    allowComponentEdit_->setEnabled(false);
    allowedComponentType_->setEnabled(false);
    allowedComponentField_->setEnabled(false);
    status_->setText("Running script on dedicated Editor worker...");
    currentSourceBytes_=quint64(utf8.size());
    allowReads_->setEnabled(false);
    auto const invocation=++generation_;
    QPointer<QtEditorScriptConsole> self(this);
    std::string const script(utf8.constData(),std::size_t(utf8.size()));
    auto const allowedType=componentType.toUtf8().toStdString();
    auto const allowedField=componentField.toUtf8().toStdString();
    QMetaObject::invokeMethod(worker_,
        [state=state_,self,invocation,grant,allowWrite,allowedEntity,
         componentWrite,allowedType,allowedField,
         script=std::move(script)] {
            QElapsedTimer watch;watch.start();
            QString result,error,provider;
            try {
                if(!state->runtime || state->editor_reads!=grant ||
                   state->scene_write!=allowWrite ||
                   state->write_entity_id!=allowedEntity ||
                   state->component_write!=componentWrite ||
                   state->allowed_component_type!=allowedType ||
                   state->allowed_component_field!=allowedField) {
                    state->runtime.reset();
                    state->editor_reads=grant;
                    state->scene_write=allowWrite;
                    state->write_entity_id=allowedEntity;
                    state->component_write=componentWrite;
                    state->allowed_component_type=allowedType;
                    state->allowed_component_field=allowedField;
                    ScriptingOptions options;
                    options.heap_limit_mb=64;
                    options.timeout_ms=1500;
                    options.max_source_bytes=65536;
                    auto fresh=std::make_unique<ScriptRuntime>(options);
                    if(!state->discovery)
                        state->discovery=state->registry->
                            publishOwned<api::RuntimeApiDiscoveryTag>(
                                {"engine.registry","northstar.editor",1,0,
                                 api::ApiContext::runtime},
                                std::make_shared<api::RuntimeApiDiscoveryTag>());
                    if(!state->discovery)
                        throw std::runtime_error("Cannot register Editor API discovery");
                    api::ScriptBridgeScope scope;
                    scope.context=api::ApiContext::editor;
                    scope.allow_editor_reads=grant;
                    scope.allow_entity_writes=
                        grant && allowWrite && allowedEntity!=0;
                    scope.allow_component_writes=
                        scope.allow_entity_writes && componentWrite &&
                        !allowedType.empty() && !allowedField.empty();
                    auto const* verbose=std::getenv("NORTHSTARCPP_SCRIPT_API_TRACE");
                    scope.trace_success=verbose && std::string_view(verbose)=="1";
                    scope.diagnostics=[self](api::ScriptBridgeEvent const& e) {
                        if(!self)return;
                        // Values and script source are deliberately excluded.
                        QString const message=QString(
                            "phase=api.call status=%1 namespace=%2 method=%3 "
                            "duration_us=%4 args_bytes=%5 result_bytes=%6 "
                            "result_kind=%7 result_count=%8")
                            .arg(QString::fromStdString(e.outcome))
                            .arg(QString::fromStdString(e.capability))
                            .arg(QString::fromStdString(e.method))
                            .arg(e.elapsed_us).arg(e.args_bytes)
                            .arg(e.result_bytes)
                            .arg(QString::fromStdString(e.result_kind))
                            .arg(e.result_count);
                        QMetaObject::invokeMethod(self.data(),[self,message] {
                            if(self && self->report_sink_)try {
                                self->report_sink_(message);
                            }catch(...){};
                        },Qt::QueuedConnection);
                    };
                    api::bind_engine_api_registry(*fresh,state->registry,scope);
                    bind_scene_methods(*fresh,state->registry,grant,
                                       allowWrite,allowedEntity);
                    bind_command_methods(*fresh,state->registry,grant,
                                         allowWrite,allowedEntity,
                                         componentWrite,allowedType,allowedField);
                    state->runtime=std::move(fresh);
                }
                provider=QString::fromStdString(state->runtime->provider_name());
                auto const json=state->runtime->evaluate(script,"editor://script-console");
                if(json.size()>1048576)
                    throw std::length_error("Script result exceeds 1 MiB");
                result=QString::fromUtf8(json.data(),int(json.size()));
            }catch(std::exception const& e) {
                error=QString::fromUtf8(e.what()).left(4000);
            }catch(...) {
                error="Non-standard script provider exception";
            }
            auto const elapsed=quint64(watch.nsecsElapsed()/1000);
            if(self)
                QMetaObject::invokeMethod(self.data(),
                    [self,result=std::move(result),error=std::move(error),
                     elapsed,invocation,provider=std::move(provider)] {
                        if(self)self->displayResult(result,error,elapsed,
                                                    invocation,provider);
                    },Qt::QueuedConnection);
        },Qt::QueuedConnection);
}

void QtEditorScriptConsole::resetContext() {
    if(busy_)return;
    if(!worker_) {
        status_->setText("Script context not initialized; no reset needed");
        return;
    }
    busy_=true;
    run_->setEnabled(false);reset_->setEnabled(false);
    status_->setText("Resetting isolated script context...");
    QPointer<QtEditorScriptConsole> self(this);
    QMetaObject::invokeMethod(worker_,[state=state_,self] {
        state->runtime.reset();
        if(self)
            QMetaObject::invokeMethod(self.data(),[self] {
                if(!self)return;
                self->busy_=false;
                self->run_->setEnabled(true);self->reset_->setEnabled(true);
                self->status_->setText("Script context reset (new context on next run)");
            },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}

void QtEditorScriptConsole::displayResult(
    QString json,QString error,quint64 elapsedUs,
    quint64 executionId,QString provider) {
    busy_=false;
    run_->setEnabled(true);reset_->setEnabled(true);
    allowReads_->setEnabled(true);
    allowSceneEdit_->setEnabled(true);
    editEntityId_->setEnabled(true);
    allowComponentEdit_->setEnabled(true);
    allowedComponentType_->setEnabled(true);
    allowedComponentField_->setEnabled(true);
    auto const passed=error.isEmpty();
    auto* record=new QTreeWidgetItem(results_,{
        QString("Run #%1").arg(executionId),
        passed?"PASS":"ERROR",
        QString("%1 μs").arg(elapsedUs),"editor://script-console"});
    record->setToolTip(0,QString("provider=%1; origin=editor://script-console; "
         "result_bytes=%2").arg(provider).arg(json.toUtf8().size()));
    if(passed) {
        lastJson_=json;
        int remaining=1500;
        if(json.toUtf8().size()>262144) {
            new QTreeWidgetItem(record,{"Preview","JSON too large (>256 KiB)",
                                       "notice",""});
        }else {
            // A top-level primitive is wrapped for QJsonDocument parsing.
            QByteArray const wrapped="{\"result\":"+json.toUtf8()+"}";
            QJsonParseError parseError{};
            auto parsed=QJsonDocument::fromJson(wrapped,&parseError);
            if(parseError.error==QJsonParseError::NoError &&
               parsed.isObject()) {
                append_json(record,"result",
                    parsed.object().value("result"),0,remaining);
                if(!remaining)
                    new QTreeWidgetItem(record,{"…","1500-node preview limit",
                                                "notice",""});
            } else
                new QTreeWidgetItem(record,{"Raw JSON",
                    json.left(3000),"text","script.result"});
        }
    }else {
        lastJson_.clear();
        new QTreeWidgetItem(record,{"Exception",error,"error","ScriptRuntime"});
    }
    record->setExpanded(true);
    if(results_->topLevelItemCount()>25)
        delete results_->takeTopLevelItem(0);
    status_->setText(QString("Run #%1 | %2 | %3 μs | provider=%4 | "
                             "origin=editor://script-console")
        .arg(executionId).arg(passed?"PASS":"ERROR")
        .arg(elapsedUs).arg(provider.isEmpty()?"unavailable":provider));
    if(report_sink_) {
        QString kind="error";
        int itemCount=0;
        if(passed) {
            QJsonParseError parseError{};
            auto parsed=QJsonDocument::fromJson(
                "{\"result\":"+json.toUtf8()+"}",&parseError);
            if(parseError.error==QJsonParseError::NoError && parsed.isObject()) {
                auto const result=parsed.object().value("result");
                kind=type_name(result);
                itemCount=result.isArray()?result.toArray().size():
                          result.isObject()?result.toObject().size():1;
            } else kind="unknown";
        }
        // Audit metadata only; never persist script source, values, or
        // exception payloads into global engine diagnostics.
        try {
            report_sink_(QString(
                "phase=script.evaluate status=%1 run=%2 "
                "origin=editor_console provider=%3 editor_reads=%4 "
                "duration_us=%5 source_bytes=%6 result_bytes=%7 "
                "result_kind=%8 result_items=%9")
                .arg(passed?"PASS":"ERROR").arg(executionId)
                .arg(provider.isEmpty()?"unavailable":provider)
                .arg(allowReads_->isChecked()?"true":"false")
                .arg(elapsedUs).arg(currentSourceBytes_)
                .arg(json.toUtf8().size()).arg(kind).arg(itemCount));
        }catch(...){} // logger failure cannot break editor
    }
}

void QtEditorWindow::setupScriptConsole(QMenu* viewMenu) {
    scriptConsoleDock_=new QDockWidget("Editor Script Console",this);
    scriptConsoleDock_->setObjectName("editorScriptConsoleDock");
    scriptConsoleDock_->setFeatures(QDockWidget::DockWidgetClosable |
                                    QDockWidget::DockWidgetMovable |
                                    QDockWidget::DockWidgetFloatable);
    extensionController_=new QtEditorExtensionController(
        engine_api_registry_,this);
    scriptConsole_=new QtEditorScriptConsole(engine_api_registry_,
        scriptConsoleDock_,extensionController_);
    scriptConsoleDock_->setWidget(scriptConsole_);
    addDockWidget(Qt::BottomDockWidgetArea,scriptConsoleDock_);
    scriptConsoleDock_->hide();
    auto* show=viewMenu->addAction("Editor Script Console");
    show->setObjectName("showEditorScriptConsoleAction");
    show->setShortcut(QKeySequence("Ctrl+Shift+J"));
    // Project mod lifecycle is available without opening Script Console.
    // Loading is always explicit; this menu path grants reads only.
    auto* loadMods=viewMenu->addAction("Load Project Extensions (read-only)");
    loadMods->setObjectName("loadEditorProjectExtensionsAction");
    connect(loadMods,&QAction::triggered,this,[this] {
        if(!extensionController_)return;
        QtEditorExtensionController::Authorization grant;
        grant.metadata_read=true;
        extensionController_->load(std::move(grant));
    });
    auto* unloadMods=viewMenu->addAction("Unload Project Extensions");
    unloadMods->setObjectName("unloadEditorProjectExtensionsAction");
    connect(unloadMods,&QAction::triggered,this,[this] {
        if(extensionController_)extensionController_->unload();
    });
    connect(show,&QAction::triggered,this,[this] {
        if(!scriptConsoleDock_)return;
        scriptConsoleDock_->show();
        scriptConsoleDock_->raise();
    });
}
} // namespace northstarcpp::editor
