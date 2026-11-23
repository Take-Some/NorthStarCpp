// NorthStarCpp: engine-owned project extension lifecycle, independent of Qt.
// Call on one dedicated V8 worker; only approved API binders may be installed.
#pragma once
#include <northstarcpp/script_extension_host.hpp>
#include <northstarcpp/assets.hpp>
#include <memory>
#include <map>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace northstarcpp::script_extensions {
struct ReloadIssue {
    std::string id,error;
};
struct PermissionAudit {
    std::string id;
    bool enabled=false,editor_metadata_read=false;
    bool editor_entity_write=false,editor_component_write=false;
    std::uint64_t allowed_entity_id=0;
    std::string allowed_component_type,allowed_component_field;
};
struct ReloadReport {
    std::size_t updated=0;
    std::vector<Status> installed;
    std::vector<ReloadIssue> rejected;
    std::vector<PermissionAudit> audit;
};
class ProjectService final {
public:
    explicit ProjectService(Host::BindRuntime bind,ScriptingOptions options={})
        : bind_(std::move(bind)),options_(options) {
        if(!bind_)throw std::invalid_argument("Missing extension API binder");
    }
    ProjectService(ProjectService const&)=delete;
    ProjectService& operator=(ProjectService const&)=delete;
    ~ProjectService(){shutdown();}
    // Switching the project or authorization scope revokes old V8 realms.
    // Refreshing a VFS lease in the same scope retains healthy generations.
    void mount(std::string project,std::string policy,
               std::shared_ptr<AssetStore> assets) {
        if(project.empty() || !assets)
            throw std::invalid_argument("Project extension VFS required");
        if(host_ && project_==project && policy_==policy && asset_reader_) {
            assets_=std::move(assets);
            return;
        }
        shutdown();
        assets_=std::move(assets);
        asset_reader_=true;
        reader_=[this](std::string const& virtual_path) {
            if(!assets_)throw std::runtime_error("Extension VFS lease revoked");
            auto const size=assets_->size(virtual_path);
            if(!size || size>512u*1024u)
                throw std::invalid_argument("Extension source absent or oversized");
            auto bytes=assets_->read(virtual_path);
            if(bytes.size()!=size || bytes.size()>512u*1024u)
                throw std::runtime_error("Extension VFS read incomplete");
            return std::string(
                reinterpret_cast<char const*>(bytes.data()),bytes.size());
        };
        project_=std::move(project);
        policy_=std::move(policy);
        host_=std::make_unique<Host>(
            [this](std::string const& path){return read_source(path);},
            bind_,options_);
    }
    // Non-Qt host integrations may provide another bounded VFS reader.
    // The scope semantics are identical to the AssetStore-backed mount.
    void mount(std::string project,std::string policy,Host::ReadSource reader) {
        if(project.empty() || !reader)
            throw std::invalid_argument("Extension source provider required");
        if(host_ && project_==project && policy_==policy && !asset_reader_) {
            reader_=std::move(reader);
            return;
        }
        shutdown();
        reader_=std::move(reader);
        project_=std::move(project);
        policy_=std::move(policy);
        host_=std::make_unique<Host>(
            [this](std::string const& path){return read_source(path);},
            bind_,options_);
    }
    AssetStore const& assets() const {
        if(!assets_)throw std::runtime_error("Extension VFS not mounted");
        return *assets_;
    }
    ReloadReport reconcile(std::vector<Manifest> const& manifests) {
        if(!host_)throw std::runtime_error("Extension service not mounted");
        std::map<std::string,Manifest const*> by_id;
        std::vector<Manifest const*> ordered;
        try {
            if(manifests.size()>16)
                throw std::length_error("Too many project extensions");
            for(auto const& manifest:manifests) {
                Host::check_manifest(manifest);
                if(!by_id.emplace(manifest.id,&manifest).second)
                    throw std::invalid_argument("Duplicate extension identity");
            }
            std::map<std::string,int> visited;
            std::function<void(std::string const&)> visit=
                [&](std::string const& id) {
                    auto& status=visited[id];
                    if(status==1)throw std::invalid_argument(
                        "Cyclic extension dependency");
                    if(status==2)return;
                    status=1;
                    auto const* manifest=by_id.at(id);
                    for(auto const& dependency:manifest->dependencies)
                        if(by_id.count(dependency))visit(dependency);
                    status=2;
                    ordered.push_back(manifest);
                };
            for(auto const& manifest:manifests)visit(manifest.id);
        }catch(...) {
            host_->clear();
            throw;
        }
        ReloadReport report;
        std::unordered_set<std::string> enabled;
        for(auto const& manifest:manifests) {
            if(manifest.enabled)enabled.insert(manifest.id);
            report.audit.push_back({manifest.id,manifest.enabled,
                manifest.editor_metadata_read,manifest.editor_entity_write,
                manifest.editor_component_write,manifest.allowed_entity_id,
                manifest.allowed_component_type,manifest.allowed_component_field});
        }
        // Revoke disabled and removed extensions before any dependent is loaded.
        for(auto const& active:host_->list())
            if(!enabled.count(active.id))host_->unload(active.id);
        std::unordered_set<std::string> resolved;
        for(auto const* manifest:ordered) {
            if(!manifest->enabled)continue;
            bool blocked=false;
            for(auto const& dep:manifest->dependencies)
                if(!resolved.count(dep)){blocked=true;break;}
            if(blocked) {
                host_->unload(manifest->id);
                report.rejected.push_back({
                    manifest->id,"Missing, disabled or failed dependency"});
                continue;
            }
            try {
                if(host_->load(*manifest))++report.updated;
                resolved.insert(manifest->id);
            }catch(std::exception const& e) {
                report.rejected.push_back({manifest->id,e.what()});
            }catch(...) {
                report.rejected.push_back({
                    manifest->id,"Unknown extension failure"});
            }
        }
        report.installed=host_->list();
        return report;
    }
    std::vector<Status> list() const {
        return host_?host_->list():std::vector<Status>{};
    }
    std::vector<Host::HeapSample> heap_samples() const {
        return host_?host_->heap_samples():std::vector<Host::HeapSample>{};
    }
    std::vector<EventResult> dispatchEvent(
        std::string_view name,std::string_view payload="null") {
        return host_?host_->dispatchEvent(name,payload):
            std::vector<EventResult>{};
    }
    void revoke() noexcept {if(host_)host_->clear();}
    void shutdown() noexcept {
        host_.reset(); // V8 context destructs before its VFS lease
        assets_.reset();
        reader_={};
        asset_reader_=false;
        project_.clear();
        policy_.clear();
    }
private:
    std::string read_source(std::string const& path) const {
        if(!reader_)throw std::runtime_error("Extension VFS source revoked");
        return reader_(path);
    }
    Host::BindRuntime bind_;
    ScriptingOptions options_;
    std::shared_ptr<AssetStore> assets_;
    Host::ReadSource reader_;
    bool asset_reader_=false;
    std::string project_,policy_;
    std::unique_ptr<Host> host_;
};
} // namespace northstarcpp::script_extensions
