#include "qt_editor_scene_api.hpp"
#include "qt_editor_asset_transactions.hpp"
#include <QMetaObject>
#include <QThread>
#include <QObject>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace northstarcpp::editor {
namespace {
// A pending command is cancelled if the GUI event loop does not accept it
// within 2 seconds; it cannot mutate scene state after reporting timeout.
template<class T,class F>
T on_editor_thread(QObject* owner,
                   std::shared_ptr<std::atomic<bool>> const& alive,F&& execute) {
    if(!alive->load(std::memory_order_acquire))
        throw std::runtime_error("Editor Scene API host destroyed");
    if(QThread::currentThread()==owner->thread())return execute();
    struct Request {
        std::mutex mutex;
        std::condition_variable ready;
        bool started=false,done=false,cancelled=false;
        std::optional<T> result;
        std::exception_ptr error;
    };
    auto request=std::make_shared<Request>();
    bool posted=QMetaObject::invokeMethod(owner,
        [request,alive,command=std::function<T()>(std::forward<F>(execute))] {
            {
                std::lock_guard<std::mutex> lock(request->mutex);
                if(request->cancelled)return;
                request->started=true;
                request->ready.notify_all();
            }
            std::optional<T> result;
            std::exception_ptr error;
            try {
                if(!alive->load(std::memory_order_acquire))
                    throw std::runtime_error("Editor Scene API host closed");
                result=command();
            }
            catch(...){error=std::current_exception();}
            {
                std::lock_guard<std::mutex> lock(request->mutex);
                request->result=std::move(result);
                request->error=error;
                request->done=true;
            }
            request->ready.notify_all();
        },Qt::QueuedConnection);
    if(!posted)throw std::runtime_error("Editor command dispatch unavailable");
    std::unique_lock<std::mutex> lock(request->mutex);
    if(!request->ready.wait_for(lock,std::chrono::milliseconds(2000),
                                [&]{return request->started;})) {
        request->cancelled=true;
        throw std::runtime_error("Editor GUI thread unavailable; command cancelled");
    }
    // Once execution starts we wait for its atomic authoring transaction.
    // Reporting an error while an edit can still commit would be unsafe.
    request->ready.wait(lock,[&]{return request->done;});
    if(request->error)std::rethrow_exception(request->error);
    return std::move(*request->result);
}
class QtEditorSceneApi final : public IEditorSceneApi {
public:
    QtEditorSceneApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<std::vector<EditorSceneObject>()> list,
        std::function<EditorSceneReceipt(std::uint64_t,std::string const&)> rename)
        : owner_(owner),alive_(std::move(alive)),
          list_(std::move(list)),rename_(std::move(rename)) {}
    std::vector<EditorSceneObject> listObjects() const override {
        return on_editor_thread<std::vector<EditorSceneObject>>(
            owner_,alive_,[this]{return list_();});
    }
    EditorSceneReceipt renameObject(
        std::uint64_t id,std::string const& name) const override {
        return on_editor_thread<EditorSceneReceipt>(
            owner_,alive_,[this,id,name]{return rename_(id,name);});
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<std::vector<EditorSceneObject>()> list_;
    std::function<EditorSceneReceipt(std::uint64_t,std::string const&)> rename_;
};
}
// Vehicle authoring runs on the same Qt Scene owner thread and delegates
// physics mutations to the atomic Editor Commands service.
namespace {
class QtEditorVehiclesApi final : public IEditorVehiclesApi {
public:
    QtEditorVehiclesApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<EditorVehicleAuthoringState(std::uint64_t)> describe,
        std::function<EditorCommandReceipt(std::uint64_t,float,bool,std::uint64_t)> set)
        : owner_(owner),alive_(std::move(alive)),
          describe_(std::move(describe)),set_(std::move(set)) {}
    EditorVehicleAuthoringState describe(std::uint64_t id) const override {
        return on_editor_thread<EditorVehicleAuthoringState>(
            owner_,alive_,[this,id]{return describe_(id);});
    }
    EditorCommandReceipt setPhysics(std::uint64_t id,float mass,
        bool collision,std::uint64_t revision) const override {
        return on_editor_thread<EditorCommandReceipt>(
            owner_,alive_,[this,id,mass,collision,revision] {
                return set_(id,mass,collision,revision);
            });
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<EditorVehicleAuthoringState(std::uint64_t)> describe_;
    std::function<EditorCommandReceipt(std::uint64_t,float,bool,std::uint64_t)> set_;
};
}
std::shared_ptr<IEditorVehiclesApi> make_qt_editor_vehicles_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<EditorVehicleAuthoringState(std::uint64_t)> describe,
    std::function<EditorCommandReceipt(std::uint64_t,float,bool,std::uint64_t)> set) {
    if(!owner || !alive || !describe || !set)
        throw std::invalid_argument("Editor Vehicles API needs host and callbacks");
    return std::make_shared<QtEditorVehiclesApi>(
        owner,std::move(alive),std::move(describe),std::move(set));
}
// Read-only Materials and Runtime Provider diagnostics share the Qt host.
namespace {
class QtEditorMaterialsApi final : public IEditorMaterialsApi {
public:
    QtEditorMaterialsApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<std::string(std::uint64_t)> query)
        : owner_(owner),alive_(std::move(alive)),query_(std::move(query)) {}
    std::string getAssigned(std::uint64_t id) const override {
        return on_editor_thread<std::string>(
            owner_,alive_,[this,id]{return query_(id);});
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<std::string(std::uint64_t)> query_;
};
class QtEditorRuntimeDataApi final : public IEditorRuntimeDataApi {
public:
    QtEditorRuntimeDataApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<std::vector<ProviderResolution>()> query)
        : owner_(owner),alive_(std::move(alive)),query_(std::move(query)) {}
    std::vector<ProviderResolution> listProviders() const override {
        return on_editor_thread<std::vector<ProviderResolution>>(
            owner_,alive_,[this]{return query_();});
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<std::vector<ProviderResolution>()> query_;
};
}
std::shared_ptr<IEditorMaterialsApi> make_qt_editor_materials_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::string(std::uint64_t)> query) {
    if(!owner || !alive || !query)
        throw std::invalid_argument("Editor Materials API needs host and callback");
    return std::make_shared<QtEditorMaterialsApi>(
        owner,std::move(alive),std::move(query));
}
std::shared_ptr<IEditorRuntimeDataApi> make_qt_editor_runtime_data_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::vector<ProviderResolution>()> query) {
    if(!owner || !alive || !query)
        throw std::invalid_argument("Editor Runtime API needs host and callback");
    return std::make_shared<QtEditorRuntimeDataApi>(
        owner,std::move(alive),std::move(query));
}
// Authoring command dispatch uses the same cancel-before-start Qt queue.
namespace {
class QtEditorCommandsApi final : public IEditorCommandsApi {
public:
    QtEditorCommandsApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<std::uint64_t()> revision,
        std::function<EditorCommandReceipt(EditorCommandBatch const&)> execute)
        : owner_(owner),alive_(std::move(alive)),
          revision_(std::move(revision)),execute_(std::move(execute)) {}
    std::uint64_t revision() const override {
        return on_editor_thread<std::uint64_t>(
            owner_,alive_,[this]{return revision_();});
    }
    EditorCommandReceipt execute(EditorCommandBatch const& batch) const override {
        if(batch.operations.empty() || batch.operations.size()>128)
            throw std::invalid_argument("Command batch must contain 1 to 128 operations");
        return on_editor_thread<EditorCommandReceipt>(
            owner_,alive_,[this,batch]{return execute_(batch);});
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<std::uint64_t()> revision_;
    std::function<EditorCommandReceipt(EditorCommandBatch const&)> execute_;
};
}
std::shared_ptr<IEditorCommandsApi> make_qt_editor_commands_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::uint64_t()> revision,
    std::function<EditorCommandReceipt(EditorCommandBatch const&)> execute) {
    if(!owner || !alive || !revision || !execute)
        throw std::invalid_argument("Editor Commands API requires host and callbacks");
    return std::make_shared<QtEditorCommandsApi>(
        owner,std::move(alive),std::move(revision),std::move(execute));
}
// Isolated scene-data service: bounded pages and explicitly reflected
// component scalar values.  Existing public C++ ABI remains unchanged.
namespace {
class QtEditorSceneDataApi final : public IEditorSceneDataApi {
public:
    QtEditorSceneDataApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<EditorSceneObjectPage(std::uint32_t,std::uint64_t)> page,
        std::function<std::optional<EditorComponentFields>(
            std::uint64_t,std::string const&,std::uint64_t)> fields)
        : owner_(owner),alive_(std::move(alive)),
          page_(std::move(page)),fields_(std::move(fields)) {}
    EditorSceneObjectPage listObjectsPage(
        std::uint32_t page,std::uint64_t revision) const override {
        return on_editor_thread<EditorSceneObjectPage>(
            owner_,alive_,[this,page,revision] {return page_(page,revision);});
    }
    std::optional<EditorComponentFields> getComponentFields(
        std::uint64_t id,std::string const& type,
        std::uint64_t revision) const override {
        if(type.empty() || type.size()>256)
            throw std::invalid_argument("Invalid component type identifier");
        return on_editor_thread<std::optional<EditorComponentFields>>(
            owner_,alive_,[this,id,type,revision] {
                return fields_(id,type,revision);
            });
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<EditorSceneObjectPage(std::uint32_t,std::uint64_t)> page_;
    std::function<std::optional<EditorComponentFields>(
        std::uint64_t,std::string const&,std::uint64_t)> fields_;
};
}
std::shared_ptr<IEditorSceneDataApi> make_qt_editor_scene_data_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<EditorSceneObjectPage(std::uint32_t,std::uint64_t)> page,
    std::function<std::optional<EditorComponentFields>(
        std::uint64_t,std::string const&,std::uint64_t)> fields) {
    if(!owner || !alive || !page || !fields)
        throw std::invalid_argument("Editor Scene Data API requires host and callbacks");
    return std::make_shared<QtEditorSceneDataApi>(
        owner,std::move(alive),std::move(page),std::move(fields));
}
// Separate query provider keeps the public IEditorSceneApi v1.0 ABI
// unchanged. Query operations never produce Undo checkpoints.
namespace {
class QtEditorSceneQueryApi final : public IEditorSceneQueryApi {
public:
    QtEditorSceneQueryApi(QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
        std::function<EditorSceneSummary()> summary,
        std::function<std::optional<EditorSceneObjectDetails>(std::uint64_t)> get,
        std::function<std::vector<EditorSceneComponentDetails>(std::uint64_t)> components)
        : owner_(owner),alive_(std::move(alive)),
          summary_(std::move(summary)),get_(std::move(get)),
          components_(std::move(components)) {}
    EditorSceneSummary summary() const override {
        return on_editor_thread<EditorSceneSummary>(
            owner_,alive_,[this]{return summary_();});
    }
    std::optional<EditorSceneObjectDetails> getObject(
        std::uint64_t id) const override {
        return on_editor_thread<std::optional<EditorSceneObjectDetails>>(
            owner_,alive_,[this,id]{return get_(id);});
    }
    std::vector<EditorSceneComponentDetails> listComponents(
        std::uint64_t id) const override {
        return on_editor_thread<std::vector<EditorSceneComponentDetails>>(
            owner_,alive_,[this,id]{return components_(id);});
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<EditorSceneSummary()> summary_;
    std::function<std::optional<EditorSceneObjectDetails>(std::uint64_t)> get_;
    std::function<std::vector<EditorSceneComponentDetails>(std::uint64_t)> components_;
};
}
std::shared_ptr<IEditorSceneQueryApi> make_qt_editor_scene_query_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<EditorSceneSummary()> summary,
    std::function<std::optional<EditorSceneObjectDetails>(std::uint64_t)> get,
    std::function<std::vector<EditorSceneComponentDetails>(std::uint64_t)> components) {
    if(!owner || !alive || !summary || !get || !components)
        throw std::invalid_argument("Editor Scene Query API requires host and callbacks");
    return std::make_shared<QtEditorSceneQueryApi>(
        owner,std::move(alive),std::move(summary),
        std::move(get),std::move(components));
}
std::shared_ptr<IEditorSceneApi> make_qt_editor_scene_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::vector<EditorSceneObject>()> list,
    std::function<EditorSceneReceipt(std::uint64_t,std::string const&)> rename) {
    if(!owner || !alive || !list || !rename)
        throw std::invalid_argument("Editor Scene API requires owner and callbacks");
    return std::make_shared<QtEditorSceneApi>(owner,std::move(alive),
                                               std::move(list),
                                               std::move(rename));
}
// Public asset transactions dispatch on the owning Editor thread. They hold
// no Qt widget, and every mutation is CAS-validated by the resource service.
namespace {
class QtEditorAssetTransactionsApi final:public IEditorAssetTransactionsApi {
public:
    QtEditorAssetTransactionsApi(QObject* owner,
        std::shared_ptr<std::atomic<bool>> alive,
        std::function<std::shared_ptr<EditorAssetTransactions>()> service,
        std::function<void(std::string const&)> on_commit)
        :owner_(owner),alive_(std::move(alive)),service_(std::move(service)),
         on_commit_(std::move(on_commit)){}
    EditorAssetDocument read(std::string const& ref) const override {
        return on_editor_thread<EditorAssetDocument>(
            owner_,alive_,[this,ref]{return service_()->read(ref);});
    }
    EditorAssetTransactionReceipt replaceYmatXml(
        std::string const& ref,std::string const& xml,
        std::string const& expected) const override {
        return on_editor_thread<EditorAssetTransactionReceipt>(
            owner_,alive_,[this,ref,xml,expected] {
                auto result=service_()->replaceYmatXml(ref,xml,expected);
                if(result.changed && on_commit_)on_commit_(ref);
                return result;
            });
    }
    EditorAssetTransactionReceipt setVehicleScalar(
        std::string const& ref,std::string const& section,
        std::uint32_t wheel,std::string const& field,float value,
        std::string const& expected) const override {
        return on_editor_thread<EditorAssetTransactionReceipt>(
            owner_,alive_,[this,ref,section,wheel,field,value,expected] {
                auto result=service_()->setVehicleScalar(
                    ref,section,wheel,field,value,expected);
                if(result.changed && on_commit_)on_commit_(ref);
                return result;
            });
    }
    EditorAssetTransactionReceipt undo(
        std::string const& ref,std::string const& expected) const override {
        return on_editor_thread<EditorAssetTransactionReceipt>(
            owner_,alive_,[this,ref,expected] {
                return service_()->undo(ref,expected);
            });
    }
    EditorAssetTransactionReceipt redo(
        std::string const& ref,std::string const& expected) const override {
        return on_editor_thread<EditorAssetTransactionReceipt>(
            owner_,alive_,[this,ref,expected] {
                return service_()->redo(ref,expected);
            });
    }
private:
    QObject* owner_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::function<std::shared_ptr<EditorAssetTransactions>()> service_;
    std::function<void(std::string const&)> on_commit_;
};
}
std::shared_ptr<IEditorAssetTransactionsApi> make_qt_editor_asset_transactions_api(
    QObject* owner,std::shared_ptr<std::atomic<bool>> alive,
    std::function<std::shared_ptr<EditorAssetTransactions>()> current_service,
    std::function<void(std::string const&)> on_commit) {
    if(!owner || !alive || !current_service)
        throw std::invalid_argument("Editor asset transactions require a host");
    return std::make_shared<QtEditorAssetTransactionsApi>(
        owner,std::move(alive),std::move(current_service),
        std::move(on_commit));
}
} // namespace northstarcpp::editor
