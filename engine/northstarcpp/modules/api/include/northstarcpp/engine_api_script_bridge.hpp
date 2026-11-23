// NorthStar C++ Engine API Registry -> existing ScriptRuntime::bind bridge.
// No new V8 engine, native pointer exposure, or automatic editor permissions.
// Generated inventory and TypeScript declarations share a JSON schema.
#pragma once
#include <northstarcpp/engine_api_registry.hpp>
#include <northstarcpp/editor_asset_catalog_api.hpp>
#include <northstarcpp/editor_materials_api.hpp>
#include <northstarcpp/editor_runtime_data_api.hpp>
#include <northstarcpp/editor_vehicles_api.hpp>
#include <northstarcpp/editor_component_reflection_api.hpp>
#include <northstarcpp/engine_api_script_contracts_generated.hpp>
#include <cstdint>
#include <limits>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace northstarcpp::api {
// Marker for the genuinely installed runtime discovery endpoint.
struct RuntimeApiDiscoveryTag final {};
struct ScriptBridgeEvent {
    std::string capability;
    std::string method;
    std::string outcome; // PASS, SLOW, ERROR
    std::size_t args_bytes=0;
    std::size_t result_bytes=0;
    std::uint64_t elapsed_us=0;
    std::string result_kind; // number, array, unknown
    std::uint64_t result_count=0; // number or top-level array items
};
// Only metadata and byte counts are recorded; never script arguments/results.
struct ScriptBridgeScope {
    ApiContext context=ApiContext::runtime;
    bool allow_editor_reads=false;
    bool allow_entity_writes=false;
    bool allow_component_writes=false;
    std::function<void(ScriptBridgeEvent const&)> diagnostics{};
    bool trace_success=false;
};

namespace detail {
inline std::string json_string(std::string_view text) {
    std::string value="\"";
    value.reserve(text.size()+2);
    for(unsigned char ch:text) {
        switch(ch) {
            case '"':value+="\\\"";break;
            case '\\':value+="\\\\";break;
            case '\b':value+="\\b";break;
            case '\f':value+="\\f";break;
            case '\n':value+="\\n";break;
            case '\r':value+="\\r";break;
            case '\t':value+="\\t";break;
            default:
                if(ch<32) {
                    char buf[7]{};
                    std::snprintf(buf,sizeof(buf),"\\u%04x",unsigned(ch));
                    value+=buf;
                }else value.push_back(char(ch));
        }
    }
    return value+"\"";
}

inline std::pair<std::string,std::uint64_t> result_shape(
    std::string_view result) noexcept {
    // Public bridge responses are generated JSON. Never include data values
    // other than numeric counts from count() in logs.
    if(result.empty())return {"unknown",0};
    if(result.front()>='0' && result.front()<='9') {
        std::uint64_t value=0;
        for(char ch:result) {
            if(ch<'0' || ch>'9' || value>(UINT64_MAX-9)/10)
                return {"unknown",0};
            value=value*10+static_cast<unsigned>(ch-'0');
        }
        return {"number",value};
    }
    if(result.front()!='[' || result.back()!=']')return {"unknown",0};
    if(result.size()==2)return {"array",0};
    bool string=false,escaped=false;
    int nesting=0;
    std::uint64_t count=1;
    for(std::size_t i=1;i+1<result.size();++i) {
        auto const ch=result[i];
        if(string) {
            if(escaped)escaped=false;
            else if(ch=='\\')escaped=true;
            else if(ch=='"')string=false;
        }else if(ch=='"')string=true;
        else if(ch=='{' || ch=='[')++nesting;
        else if(ch=='}' || ch==']')--nesting;
        else if(ch==',' && nesting==0)++count;
        if(nesting<0)return {"unknown",0};
    }
    return string || nesting!=0?
        std::pair<std::string,std::uint64_t>{"unknown",0}:
        std::pair<std::string,std::uint64_t>{"array",count};
}

inline void append_limited(std::string& out,std::string_view value) {
    constexpr std::size_t max_response=1024*1024;
    if(out.size()+value.size()>max_response)
        throw std::length_error("Engine API metadata response exceeds 1 MiB");
    out.append(value);
}

inline std::uint32_t page_index(std::string_view args) {
    if(args.size()<3 || args.size()>32 || args.front()!='[' ||
       args.back()!=']')
        throw std::invalid_argument("listPage expects [non-negative integer]");
    auto const raw=args.substr(1,args.size()-2);
    if(raw.empty())throw std::invalid_argument("Missing asset page index");
    std::uint64_t n=0;
    for(char c:raw) {
        if(c<'0' || c>'9')
            throw std::invalid_argument("Asset page index must be an integer");
        if(n>(UINT32_MAX-static_cast<unsigned>(c-'0'))/10u)
            throw std::out_of_range("Asset page index too large");
        n=n*10+static_cast<unsigned>(c-'0');
    }
    return static_cast<std::uint32_t>(n);
}
inline char const* asset_kind(editor::AssetKind kind) {
    switch(kind) {
    case editor::AssetKind::folder:return "folder";
    case editor::AssetKind::mesh:return "mesh";
    case editor::AssetKind::material:return "material";
    case editor::AssetKind::texture:return "texture";
    case editor::AssetKind::audio:return "audio";
    case editor::AssetKind::scene:return "scene";
    case editor::AssetKind::script:return "script";
    case editor::AssetKind::animation:return "animation";
    case editor::AssetKind::shader:return "shader";
    case editor::AssetKind::other:return "other";
    case editor::AssetKind::prefab:return "prefab";
    case editor::AssetKind::character:return "character";
    case editor::AssetKind::material_function:return "material_function";
    case editor::AssetKind::skeleton:return "skeleton";
    case editor::AssetKind::collision:return "collision";
    case editor::AssetKind::ui_document:return "ui_document";
    case editor::AssetKind::particle:return "particle";
    }
    return "other";
}
inline std::string dispatch(
    EngineApiRegistry const& registry,ScriptBridgeScope scope,
    std::string_view capability,std::string_view method,std::string_view args) {
    // V8 passes JSON-serialized positional parameters. Read-only catalog
    // pagination is bounded and all other metadata calls take no arguments.
    if(method!="listPage" && method!="getAssigned" &&
       method!="describe" && args!="[]")
        throw std::invalid_argument("Engine API metadata method takes no arguments");
    if(capability=="engine.registry" && method=="listServices") {
        auto const visible=scope.context==ApiContext::editor &&
            scope.allow_editor_reads?ApiContext::editor:ApiContext::runtime;
        auto entries=registry.describe(visible);
        if(entries.size()>4096)
            throw std::length_error("Too many registered API descriptors");
        std::string out="[";
        for(auto const& e:entries) {
            if(out.size()>1)append_limited(out,",");
            append_limited(out,"{\"name\":");
            append_limited(out,json_string(e.name));
            append_limited(out,",\"provider\":");
            append_limited(out,json_string(e.provider));
            append_limited(out,",\"major\":");
            append_limited(out,std::to_string(e.major));
            append_limited(out,",\"minor\":");
            append_limited(out,std::to_string(e.minor));
            append_limited(out,",\"context\":");
            append_limited(out,e.context==ApiContext::editor?
                           "\"editor\"}":"\"runtime\"}");
        }
        append_limited(out,"]");
        return out;
    }
    if(capability=="engine.registry" && method=="listMethods") {
        // Reflection-like JavaScript method inventory generated from the SDK
        // contract. A method's grant is not evidence of provider availability:
        // scripts use listServices() to inspect registered implementations.
        std::string out="[";
        std::size_t count=0;
        for(auto const& spec:script_method_contracts) {
            if(spec.editor_only &&
               (scope.context!=ApiContext::editor || !scope.allow_editor_reads))
                continue; // runtime mods never discover Editor-only methods
            if(++count>4096)
                throw std::length_error("Engine API method inventory too large");
            bool granted=true;
            if(std::string_view(spec.permission)=="editor.entity.write")
                granted=scope.allow_entity_writes;
            else if(std::string_view(spec.permission)=="editor.component.write")
                granted=scope.allow_component_writes;
            if(out.size()>1)append_limited(out,",");
            append_limited(out,"{\"capability\":");
            append_limited(out,json_string(spec.capability));
            append_limited(out,",\"method\":");
            append_limited(out,json_string(spec.method));
            append_limited(out,",\"context\":");
            append_limited(out,spec.editor_only?"\"editor\"":"\"runtime\"");
            append_limited(out,",\"permission\":");
            append_limited(out,json_string(spec.permission));
            append_limited(out,",\"returns\":");
            append_limited(out,json_string(spec.returns));
            append_limited(out,",\"params\":");
            append_limited(out,spec.params_json); // generated, validated JSON
            append_limited(out,",\"granted\":");
            append_limited(out,granted?"true}":"false}");
        }
        append_limited(out,"]");
        return out;
    }
    if(scope.context!=ApiContext::editor || !scope.allow_editor_reads)
        throw std::runtime_error("Editor API capability denied");
    if(method=="count" &&
       (capability=="engine.editor.assets.project" ||
        capability=="engine.editor.assets.shared")) {
        auto service=registry.resolve<editor::IAssetCatalogReader>(
            std::string(capability),ApiContext::editor);
        if(!service)
            throw std::runtime_error("Asset catalog service unavailable");
        return std::to_string(service->count());
    }
    if(method=="listPage" &&
       (capability=="engine.editor.assets.project" ||
        capability=="engine.editor.assets.shared")) {
        auto const page=page_index(args);
        auto service=registry.resolve<editor::IAssetCatalogReader>(
            std::string(capability),ApiContext::editor);
        if(!service)
            throw std::runtime_error("Asset catalog service unavailable");
        auto const& records=service->records(); // immutable indexed snapshot
        constexpr std::size_t page_size=128;
        if(static_cast<std::size_t>(page)>=
           (records.size()/page_size + (records.size()%page_size!=0)))
            return "[]";
        std::size_t const begin=static_cast<std::size_t>(page)*page_size;
        std::size_t const end=std::min(records.size(),begin+page_size);
        std::string out="[";
        for(std::size_t i=begin;i<end;++i) {
            auto const& record=records[i];
            if(i!=begin)append_limited(out,",");
            append_limited(out,"{\"path\":");
            append_limited(out,json_string(record.virtual_path));
            append_limited(out,",\"name\":");
            append_limited(out,json_string(record.filename));
            append_limited(out,",\"kind\":");
            append_limited(out,json_string(asset_kind(record.kind)));
            append_limited(out,",\"directory\":");
            append_limited(out,record.directory?"true":"false");
            append_limited(out,",\"reference\":");
            append_limited(out,json_string(record.asset_reference()));
            append_limited(out,",\"sizeBytes\":");
            append_limited(out,json_string(std::to_string(record.size)));
            append_limited(out,",\"modifiedEpochMs\":");
            append_limited(out,json_string(std::to_string(record.modified_epoch_ms)));
            append_limited(out,",\"virtualChildCount\":");
            append_limited(out,std::to_string(record.virtual_child_count));
            append_limited(out,"}");
        }
        append_limited(out,"]");
        return out;
    }
    if(capability=="engine.editor.materials" && method=="getAssigned") {
        // Accept exactly ["decimal-id"]; reject JSON escapes, numeric IDs,
        // extra arguments and non-canonical forms at the native boundary.
        if(args.size()<5 || args.size()>24 ||
           args.substr(0,2)!="[\"" ||
           args.substr(args.size()-2)!="\"]")
            throw std::invalid_argument("getAssigned expects a decimal ID string");
        auto const text=args.substr(2,args.size()-4);
        if(text.empty() || text.size()>20)
            throw std::invalid_argument("Invalid material entity ID");
        std::uint64_t id=0;
        for(char c:text) {
            if(c<'0' || c>'9' || id>(UINT64_MAX-unsigned(c-'0'))/10u)
                throw std::invalid_argument("Invalid material entity ID");
            id=id*10u+unsigned(c-'0');
        }
        auto service=registry.resolve<editor::IEditorMaterialsApi>(
            "engine.editor.materials",ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Materials API unavailable");
        return json_string(service->getAssigned(id));
    }
    if(capability=="engine.editor.vehicles" && method=="describe") {
        if(args.size()<5 || args.size()>24 ||
           args.substr(0,2)!="[\"" ||
           args.substr(args.size()-2)!="\"]")
            throw std::invalid_argument("describe requires one decimal ID string");
        auto const raw=args.substr(2,args.size()-4);
        if(raw.empty() || raw.size()>20)
            throw std::invalid_argument("Invalid vehicle actor ID");
        std::uint64_t id=0;
        for(char c:raw) {
            if(c<'0' || c>'9' || id>(UINT64_MAX-unsigned(c-'0'))/10u)
                throw std::invalid_argument("Invalid vehicle actor ID");
            id=id*10u+unsigned(c-'0');
        }
        auto service=registry.resolve<editor::IEditorVehiclesApi>(
            "engine.editor.vehicles",ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Vehicles API unavailable");
        auto const state=service->describe(id);
        if(state.component_types.size()>128)
            throw std::length_error("Too many vehicle components");
        std::string out="{\"id\":";
        append_limited(out,json_string(std::to_string(state.entity_id)));
        append_limited(out,",\"name\":");
        append_limited(out,json_string(state.name));
        append_limited(out,",\"asset\":");
        append_limited(out,json_string(state.asset_reference));
        append_limited(out,",\"massKg\":");
        append_limited(out,std::to_string(state.mass_kg));
        append_limited(out,",\"collision\":");
        append_limited(out,state.collision?"true":"false");
        append_limited(out,",\"componentTypes\":[");
        for(auto const& kind:state.component_types) {
            if(out.back()!='[')append_limited(out,",");
            append_limited(out,json_string(kind));
        }
        append_limited(out,"]}");
        return out;
    }
    if(capability=="engine.editor.runtime" && method=="listProviders") {
        auto service=registry.resolve<editor::IEditorRuntimeDataApi>(
            "engine.editor.runtime",ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Runtime API unavailable");
        auto const providers=service->listProviders();
        if(providers.size()>256)
            throw std::length_error("Too many provider resolutions");
        std::string out="[";
        for(auto const& p:providers) {
            if(out.size()>1)append_limited(out,",");
            append_limited(out,"{\"capability\":");
            append_limited(out,json_string(p.capability));
            append_limited(out,",\"requestedProvider\":");
            append_limited(out,json_string(p.requested_provider));
            append_limited(out,",\"provider\":");
            append_limited(out,json_string(p.provider));
            append_limited(out,",\"version\":");
            append_limited(out,json_string(p.version));
            append_limited(out,",\"abi\":");
            append_limited(out,std::to_string(p.api_abi));
            append_limited(out,",\"available\":");
            append_limited(out,p.available?"true":"false");
            append_limited(out,",\"external\":");
            append_limited(out,p.external?"true":"false");
            append_limited(out,"}");
        }
        append_limited(out,"]");
        return out;
    }
    if(capability=="engine.editor.reflection.components" &&
       method=="listSchemas") {
        auto service=registry.resolve<editor::IComponentReflection>(
            std::string(capability),ApiContext::editor);
        if(!service)
            throw std::runtime_error("Component reflection service unavailable");
        auto schemas=service->schemas();
        if(schemas.size()>4096)
            throw std::length_error("Too many registered component schemas");
        std::string out="[";
        for(auto const& schema:schemas) {
            if(schema.editor_fields.size()>256)
                throw std::length_error("Component schema too large");
            if(out.size()>1)append_limited(out,",");
            append_limited(out,"{\"type\":");
            append_limited(out,json_string(schema.type));
            append_limited(out,",\"minVersion\":");
            append_limited(out,std::to_string(schema.min_version));
            append_limited(out,",\"maxVersion\":");
            append_limited(out,std::to_string(schema.max_version));
            append_limited(out,",\"editorFields\":[");
            bool first=true;
            for(auto const& f:schema.editor_fields) {
                if(!first)append_limited(out,",");
                first=false;
                append_limited(out,"{\"label\":");
                append_limited(out,json_string(f.label));
                append_limited(out,",\"kind\":");
                append_limited(out,f.kind==SceneComponentFieldKind::Float32?
                               "\"Float32\"":"\"UInt32\"");
                append_limited(out,",\"offset\":");
                append_limited(out,std::to_string(f.offset));
                append_limited(out,"}");
            }
            append_limited(out,"]}");
        }
        append_limited(out,"]");
        return out;
    }
    throw std::invalid_argument("Unknown Engine API script contract");
}
} // namespace detail

// Works with ScriptRuntime and mock registrars with the same bind() API.
// The callback holds only a weak registry: after host teardown a stale
// JavaScript method cannot dereference the old Editor state.
template<class Runtime>
void bind_engine_api_registry(Runtime& runtime,
                              std::shared_ptr<EngineApiRegistry> registry,
                              ScriptBridgeScope scope={}) {
    if(!registry)throw std::invalid_argument("Engine API registry is null");
    std::weak_ptr<EngineApiRegistry> weak=registry;
    for(auto const& contract:script_method_contracts) {
        // Scene methods require Qt main-thread dispatch and entity-scoped
        // authorization, installed by the Editor host (never by Player).
        if(std::string_view(contract.capability)=="engine.editor.scene" ||
           std::string_view(contract.capability)=="engine.editor.commands")
            continue;
        if(contract.editor_only &&
           (scope.context!=ApiContext::editor || !scope.allow_editor_reads))
            continue;
        runtime.bind(contract.capability,contract.method,
            [weak,scope,capability=std::string(contract.capability),
             method=std::string(contract.method)](std::string_view json) {
                using Clock=std::chrono::steady_clock;
                auto const started=Clock::now();
                auto publish=[&](std::string outcome,std::string_view result) {
                    if(!scope.diagnostics)return;
                    auto const elapsed=std::chrono::duration_cast<
                        std::chrono::microseconds>(Clock::now()-started).count();
                    if(outcome=="PASS" && !scope.trace_success) {
                        if(elapsed<10000)return; // only errors/slow calls
                        outcome="SLOW";
                    }
                    try {
                        auto shape=detail::result_shape(result);
                        scope.diagnostics({capability,method,std::move(outcome),
                            json.size(),result.size(),
                            static_cast<std::uint64_t>(elapsed),
                            std::move(shape.first),shape.second});
                    }catch(...){} // diagnostic sink is never fatal
                };
                try {
                    auto registry=weak.lock();
                    if(!registry)
                        throw std::runtime_error("Engine API host was destroyed");
                    auto result=detail::dispatch(
                        *registry,scope,capability,method,json);
                    publish("PASS",result);
                    return result;
                }catch(...) {
                    publish("ERROR",{});
                    throw;
                }
            });
    }
}

} // namespace northstarcpp::api
