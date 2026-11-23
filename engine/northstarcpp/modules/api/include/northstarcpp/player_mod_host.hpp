// Dedicated Player JavaScript mod host. This runtime never receives
// editor-scoped APIs, editor entities or authoring capabilities.
// Must be used on the single owning gameplay V8 thread.
#pragma once
#include <northstarcpp/script_extension_service.hpp>
#include <northstarcpp/engine_api_script_bridge.hpp>
#include <map>
#include <memory>
#include <functional>
#include <string>
#include <vector>
#include <stdexcept>
#include <utility>

namespace northstarcpp::player_mods {
struct Permissions {
    bool scene_read=false;
    bool input_read=false;
    bool entity_write=false;
    bool operator==(Permissions const& other) const noexcept {
        return scene_read==other.scene_read &&
               input_read==other.input_read &&
               entity_write==other.entity_write;
    }
    bool operator!=(Permissions const& other) const noexcept {
        return !(*this==other);
    }
};
struct Manifest {
    script_extensions::Manifest source;
    Permissions permissions;
};
struct Audit {
    std::string id;
    bool enabled=false;
    Permissions granted;
};
struct ReloadReport {
    script_extensions::ReloadReport scripts;
    std::vector<Audit> grants;
};
class PlayerModHost final {
public:
    using GameBinder=std::function<void(
        ScriptRuntime&,script_extensions::Manifest const&,Permissions const&)>;
    explicit PlayerModHost(std::shared_ptr<api::EngineApiRegistry> registry,
                           GameBinder binder={},ScriptingOptions options={})
        :registry_(std::move(registry)),binder_(std::move(binder)),
         service_([this](ScriptRuntime& runtime,
                        script_extensions::Manifest const& manifest) {
             auto it=grants_.find(manifest.id);
             if(it==grants_.end())
                 throw std::runtime_error("Player mod grant missing");
             api::ScriptBridgeScope scope;
             scope.context=api::ApiContext::runtime;
             scope.allow_editor_reads=false;
             scope.allow_entity_writes=false;
             scope.allow_component_writes=false;
             api::bind_engine_api_registry(runtime,registry_,scope);
             if(binder_)binder_(runtime,manifest,it->second);
         },options) {
        if(!registry_)throw std::invalid_argument(
            "Player Mod Host requires runtime API registry");
    }
    // Game AssetStore or virtual-source callback is provided by Player.
    // Any change of the project or base policy revokes all V8 contexts.
    void mount(std::string project,std::string policy,
               script_extensions::Host::ReadSource source) {
        bool const scopeChanged=project!=project_ || policy!=policy_;
        service_.mount(project,"player|"+policy,std::move(source));
        if(scopeChanged)grants_.clear();
        project_=std::move(project);
        policy_=std::move(policy);
    }
    ReloadReport reconcile(std::vector<Manifest> const& requested) {
        std::vector<script_extensions::Manifest> native;
        std::map<std::string,Permissions> next;
        ReloadReport result;
        // Validate the complete requested grant set before executing any JS.
        try {
        for(auto const& entry:requested) {
            auto const& script=entry.source;
            script_extensions::Host::check_manifest(script);
            if(script.editor_metadata_read || script.editor_entity_write ||
               script.editor_component_write || script.allowed_entity_id ||
               !script.allowed_component_type.empty() ||
               !script.allowed_component_field.empty()) {
                service_.revoke();grants_.clear();
                throw std::invalid_argument(
                    "Player mods cannot request Editor API permissions");
            }
            if(entry.permissions.entity_write &&
               !entry.permissions.scene_read) {
                service_.revoke();grants_.clear();
                throw std::invalid_argument(
                    "Player entity write needs explicit scene read grant");
            }
            if(!next.emplace(script.id,entry.permissions).second) {
                service_.revoke();grants_.clear();
                throw std::invalid_argument("Duplicate Player mod identity");
            }
            native.push_back(script);
            result.grants.push_back({
                script.id,script.enabled,entry.permissions});
        }
        }catch(...) {
            service_.revoke();
            grants_.clear();
            throw;
        }
        if(next!=grants_)service_.revoke(); // permission downgrade is fail-closed
        grants_=std::move(next);
        try {result.scripts=service_.reconcile(native);}
        catch(...) {service_.revoke();throw;}
        return result;
    }
    std::vector<script_extensions::EventResult> dispatch(
        std::string_view event,std::string_view json="null") {
        if(event.substr(0,17)!="northstar.player.")
            throw std::invalid_argument("Only Player events are permitted");
        return service_.dispatchEvent(event,json);
    }
    std::vector<script_extensions::Status> list() const {
        return service_.list();
    }
    std::vector<script_extensions::Host::HeapSample> heap_samples() const {
        return service_.heap_samples();
    }
    void shutdown() noexcept {
        service_.shutdown();
        grants_.clear();
        project_.clear();
        policy_.clear();
    }
private:
    std::shared_ptr<api::EngineApiRegistry> registry_;
    GameBinder binder_;
    std::map<std::string,Permissions> grants_;
    std::string project_,policy_;
    script_extensions::ProjectService service_;
};
} // namespace northstarcpp::player_mods
