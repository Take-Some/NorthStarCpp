// NorthStarCpp Script Extension Host v1: one isolated V8 context per extension.
// The host never exposes native file handles or a mutable EngineApiRegistry.
// All methods must be called on its single owning worker thread.
#pragma once
#include <northstarcpp/scripting.hpp>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <unordered_set>

namespace northstarcpp::script_extensions {
struct Manifest {
    std::string id;                 // stable ASCII mod identity
    std::string version;
    std::string entry;              // scripts/extensions/<id>/main.js
    bool editor_metadata_read=false;
    bool editor_entity_write=false;
    bool editor_component_write=false;
    std::uint64_t allowed_entity_id=0;
    std::string allowed_component_type,allowed_component_field;
    std::vector<std::string> dependencies;
    bool enabled=true;
};
struct Status {
    std::string id,version,entry;
    std::uint64_t source_hash=0;
    std::uint64_t generation=0;
    bool editor_metadata_read=false;
    bool editor_entity_write=false;
    bool editor_component_write=false;
    std::string provider;
};
struct EventResult {
    std::string id;
    bool delivered=false;
    std::string error;
};
class Host final {
public:
    using ReadSource=std::function<std::string(std::string const&)>;
    // Called on the owner thread for EVERY newly created ScriptRuntime.
    // The trusted Editor explicitly binds only approved API capabilities.
    using BindRuntime=std::function<void(ScriptRuntime&,Manifest const&)>;
    Host(ReadSource read,BindRuntime bind,ScriptingOptions options={})
        : read_(std::move(read)),bind_(std::move(bind)),options_(options) {
        if(!read_ || !bind_)throw std::invalid_argument(
            "Extension host requires VFS and API binding callbacks");
        options_.heap_limit_mb=std::min<std::uint32_t>(options_.heap_limit_mb,32u);
        options_.timeout_ms=std::min<std::uint32_t>(options_.timeout_ms,1500u);
        options_.max_source_bytes=std::min<std::uint32_t>(
            options_.max_source_bytes,512u*1024u);
    }
    Host(Host const&)=delete;
    Host& operator=(Host const&)=delete;
    ~Host(){clear();}

    // On syntax/runtime failure a running previous generation stays active.
    // Returns false for a byte-identical, unchanged extension.
    bool load(Manifest manifest) {
        check_manifest(manifest);
        if(!manifest.enabled)
            throw std::invalid_argument("Disabled extension must not be loaded");
        // A manifest may revoke or narrow permissions independently of the
        // JavaScript bytes. Never keep an old, more privileged realm alive if
        // loading that manifest fails (syntax error, missing VFS file, etc.).
        // A changed VFS entry is also a trust-boundary change.
        auto found=active_.find(manifest.id);
        auto const previous_generation=found==active_.end()?0:
            found->second.status.generation;
        if(found!=active_.end()) {
            auto const& old=found->second.permissions;
            if(old.entry!=manifest.entry ||
               old.editor_metadata_read!=manifest.editor_metadata_read ||
               old.editor_entity_write!=manifest.editor_entity_write ||
               old.editor_component_write!=manifest.editor_component_write ||
               old.allowed_entity_id!=manifest.allowed_entity_id ||
               old.allowed_component_type!=manifest.allowed_component_type ||
               old.allowed_component_field!=manifest.allowed_component_field ||
               old.dependencies!=manifest.dependencies ||
               old.enabled!=manifest.enabled) {
                unload(manifest.id);
                found=active_.end();
            }
        }
        auto text=read_(manifest.entry);
        if(text.empty() || text.size()>options_.max_source_bytes ||
           text.find('\0')!=std::string::npos)
            throw std::invalid_argument("Invalid or oversized extension source");
        auto const hash=hash_source(text);
        if(found!=active_.end() && found->second.status.source_hash==hash &&
           found->second.status.version==manifest.version &&
           found->second.status.editor_metadata_read==
               manifest.editor_metadata_read &&
           found->second.status.editor_entity_write==
               manifest.editor_entity_write &&
           found->second.status.editor_component_write==
               manifest.editor_component_write &&
           found->second.status.entry==manifest.entry &&
           found->second.permissions.allowed_entity_id==
               manifest.allowed_entity_id &&
           found->second.permissions.allowed_component_type==
               manifest.allowed_component_type &&
           found->second.permissions.allowed_component_field==
               manifest.allowed_component_field &&
           found->second.permissions.dependencies==manifest.dependencies &&
           found->second.permissions.enabled==manifest.enabled)return false;
        if(found==active_.end() && active_.size()>=16)
            throw std::length_error("Maximum 16 loaded Editor extensions");

        // Construct, bind, evaluate and notify entirely off the active map.
        // The old generation remains usable if any step throws.
        auto runtime=std::make_unique<ScriptRuntime>(options_);
        bind_(*runtime,manifest);
        runtime->evaluate(text,"vfs://"+manifest.entry);
        auto const version=previous_generation+1;
        runtime->emit_event("northstar.extension.loaded",
            "{\"id\":"+quote(manifest.id)+",\"version\":"+
            quote(manifest.version)+",\"generation\":"+std::to_string(version)+"}");
        Entry replacement{
            {manifest.id,manifest.version,manifest.entry,hash,version,
             manifest.editor_metadata_read,manifest.editor_entity_write,
             manifest.editor_component_write,runtime->provider_name()},
            manifest,std::move(runtime)};
        if(found==active_.end())active_.emplace(manifest.id,std::move(replacement));
        else {
            // Only the new generation survives; event registrations held by
            // the retired context are destroyed with that context.
            found->second=std::move(replacement);
        }
        return true;
    }
    bool unload(std::string const& id) noexcept {
        auto found=active_.find(id);
        if(found==active_.end())return false;
        try {found->second.runtime->emit_event(
            "northstar.extension.unloading","{\"id\":"+quote(id)+"}");}
        catch(...) {}
        active_.erase(found);
        return true;
    }
    void clear() noexcept {
        while(!active_.empty())unload(active_.begin()->first);
    }
    std::vector<Status> list() const {
        std::vector<Status> values;
        values.reserve(active_.size());
        for(auto const& item:active_)values.push_back(item.second.status);
        return values;
    }
    struct HeapSample {
        std::string id;
        NorthStarScriptHeapStats metrics{};
    };
    // QA-only memory sampling on the same owning V8 worker thread.
    std::vector<HeapSample> heap_samples() const {
        std::vector<HeapSample> values;
        values.reserve(active_.size());
        for(auto const& [id,entry]:active_)
            if(auto const data=entry.runtime->heap_statistics())
                values.push_back({id,*data});
        return values;
    }
    std::vector<EventResult> dispatchEvent(
        std::string_view name,std::string_view payload_json="null") {
        if(name.size()>96 || payload_json.size()>65536)
            throw std::invalid_argument("Extension event exceeds limits");
        std::vector<EventResult> results;
        results.reserve(active_.size());
        for(auto& item:active_) {
            EventResult result;
            result.id=item.first;
            try {
                item.second.runtime->emit_event(name,payload_json);
                result.delivered=true;
            }catch(std::exception const& e){result.error=e.what();}
            results.push_back(std::move(result));
        }
        return results;
    }
    static void check_manifest(Manifest const& manifest) {
        auto valid_id=[](std::string_view value) {
            if(value.empty() || value.size()>64 || value=="." || value=="..")
                return false;
            for(unsigned char ch:value)
                if(!((ch>='a' && ch<='z') || (ch>='A' && ch<='Z') ||
                    (ch>='0' && ch<='9') || ch=='_' || ch=='-'))return false;
            return true;
        };
        if(manifest.dependencies.size()>16)
            throw std::invalid_argument("Too many extension dependencies");
        std::unordered_set<std::string> dependencies;
        for(auto const& dep:manifest.dependencies)
            if(!valid_id(dep) || dep==manifest.id ||
               !dependencies.insert(dep).second)
                throw std::invalid_argument("Invalid or duplicate extension dependency");
        if((manifest.editor_entity_write &&
             (!manifest.editor_metadata_read || !manifest.allowed_entity_id)) ||
           (manifest.editor_component_write &&
             (!manifest.editor_entity_write ||
              manifest.allowed_component_type.empty() ||
              manifest.allowed_component_field.empty() ||
              manifest.allowed_component_type.size()>128 ||
              manifest.allowed_component_field.size()>128)))
            throw std::invalid_argument("Invalid editor extension authorization");
        if(!valid_id(manifest.id) || manifest.version.empty() ||
           manifest.version.size()>48 || manifest.entry.size()>256)
            throw std::invalid_argument("Invalid extension id/version/entry");
        for(unsigned char ch:manifest.version)
            if(!((ch>='a'&&ch<='z') || (ch>='A'&&ch<='Z') ||
                 (ch>='0'&&ch<='9') || ch=='.' || ch=='-' || ch=='_'))
                throw std::invalid_argument("Malformed extension version");
        auto const prefix="scripts/extensions/"+manifest.id+"/";
        for(unsigned char ch:manifest.entry)
            if(!((ch>='a'&&ch<='z') || (ch>='A'&&ch<='Z') ||
                 (ch>='0'&&ch<='9') || ch=='/' || ch=='.' ||
                 ch=='_' || ch=='-'))
                throw std::invalid_argument("Unsafe extension virtual path character");
        if(manifest.entry.compare(0,prefix.size(),prefix)!=0 ||
           manifest.entry.find("..")!=std::string::npos ||
           manifest.entry.find('\\')!=std::string::npos ||
           manifest.entry.find(':')!=std::string::npos ||
           manifest.entry.find("//")!=std::string::npos ||
           (manifest.entry.size()>=3 &&
            manifest.entry.substr(manifest.entry.size()-3)!=".js" &&
            (manifest.entry.size()<4 ||
             manifest.entry.substr(manifest.entry.size()-4)!=".mjs")))
            throw std::invalid_argument("Extension entry must stay in its VFS folder");
    }
private:
    struct Entry {
        Status status;
        Manifest permissions;
        std::unique_ptr<ScriptRuntime> runtime;
    };
    static std::uint64_t hash_source(std::string_view text) noexcept {
        std::uint64_t h=14695981039346656037ull;
        for(unsigned char ch:text){h^=ch;h*=1099511628211ull;}
        return h;
    }
    static std::string quote(std::string_view input) {
        std::string out="\"";
        for(unsigned char ch:input) {
            if(ch=='"' || ch=='\\')out.push_back('\\');
            if(ch<32)throw std::invalid_argument("Unexpected control in identity");
            out.push_back(char(ch));
        }
        out.push_back('"');return out;
    }
    ReadSource read_;
    BindRuntime bind_;
    ScriptingOptions options_;
    std::map<std::string,Entry> active_;
};
} // namespace northstarcpp::script_extensions
