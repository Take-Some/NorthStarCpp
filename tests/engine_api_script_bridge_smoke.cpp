#include <northstarcpp/engine_api_script_bridge.hpp>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <functional>
#include <vector>

using namespace northstarcpp;
using namespace northstarcpp::api;
using namespace northstarcpp::editor;

static void check(bool condition,char const* error) {
    if(!condition)throw std::runtime_error(error);
}
struct FakeRuntime {
    using Handler=std::function<std::string(std::string_view)>;
    std::unordered_map<std::string,Handler> callbacks;
    void bind(std::string ns,std::string method,Handler handler) {
        callbacks.insert_or_assign(ns+"."+method,std::move(handler));
    }
    bool contains(std::string const& name) const {
        return callbacks.find(name)!=callbacks.end();
    }
    std::string call(std::string const& name,std::string_view json="[]") const {
        return callbacks.at(name)(json);
    }
};

struct TestReflection : IComponentReflection {
    std::optional<SceneComponentSchemaInfo> schema(std::string const& name) const override {
        if(name!="engine.test.demo")return std::nullopt;
        return schemas().front();
    }
    std::vector<SceneComponentSchemaInfo> schemas() const override {
        SceneComponentSchemaInfo s;
        s.type="engine.test.demo";
        s.min_version=1;
        s.max_version=2;
        s.editor_fields={{"Energy",SceneComponentFieldKind::Float32,4},
                         {"State",SceneComponentFieldKind::UInt32,0}};
        return {s};
    }
    std::optional<SceneComponentFieldValue> read(
        SceneComponentBlob const&,SceneComponentField const&) const override {
        return std::nullopt;
    }
};

struct TestMaterials : IEditorMaterialsApi {
    std::string getAssigned(std::uint64_t id) const override {
        if(id!=17)throw std::out_of_range("Unknown actor");
        return "materials/test.ymat@m00";
    }
};
struct TestVehicles : IEditorVehiclesApi {
    EditorVehicleAuthoringState describe(std::uint64_t id) const override {
        if(id!=17)throw std::out_of_range("Vehicle scene ID unknown");
        EditorVehicleAuthoringState result;
        result.entity_id=id;
        result.name="Test Bus";
        result.asset_reference="vehicles/bus.ydd";
        result.mass_kg=11000.f;
        result.collision=true;
        result.component_types={"engine.vehicle.rig"};
        return result;
    }
    EditorCommandReceipt setPhysics(std::uint64_t,float,bool,
        std::uint64_t) const override {
        throw std::runtime_error("Mock write must never be reachable from Script API");
    }
};
struct TestRuntime : IEditorRuntimeDataApi {
    std::vector<ProviderResolution> listProviders() const override {
        ProviderResolution entry;
        entry.capability="engine.render";
        entry.requested_provider="d3d12";
        entry.provider="test_renderer";
        entry.version="1.0";
        entry.source="C:/secret/private/provider.dll";
        entry.error="do-not-disclose-private-path";
        entry.api_abi=3;
        entry.external=true;
        entry.available=true;
        return {entry};
    }
};
int main() {
    try {
        auto host=std::make_shared<EngineApiRegistry>();
        auto reader=std::make_shared<AssetCatalogSnapshot>(
            std::vector<AssetRecord>{{"vehicles/bus.ydd","bus.ydd"}});
        std::shared_ptr<IAssetCatalogReader> service=reader;
        auto project=host->publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","builtin",1,0,ApiContext::editor},
            service);
        auto reflection=host->publishOwned<IComponentReflection>(
            {"engine.editor.reflection.components","builtin",1,0,ApiContext::editor},
            std::shared_ptr<IComponentReflection>(std::make_shared<TestReflection>()));
        auto materials=host->publishOwned<IEditorMaterialsApi>(
            {"engine.editor.materials","builtin",1,0,ApiContext::editor},
            std::make_shared<TestMaterials>());
        auto vehicles=host->publishOwned<IEditorVehiclesApi>(
            {"engine.editor.vehicles","builtin",1,0,ApiContext::editor},
            std::make_shared<TestVehicles>());
        auto diagnostics=host->publishOwned<IEditorRuntimeDataApi>(
            {"engine.editor.runtime","builtin",1,0,ApiContext::editor},
            std::make_shared<TestRuntime>());
        auto runtime_lease=host->publishOwned<int>(
            {"engine.runtime.dummy","builtin",1,0,ApiContext::runtime},
            std::make_shared<int>(42));
        FakeRuntime player;
        bind_engine_api_registry(player,host);
        check(player.contains("engine.registry.listServices") &&
              player.contains("engine.registry.listMethods"),
              "runtime discovery was not installed");
        check(!player.contains("engine.editor.vehicles.describe"),
              "Vehicle authoring API leaked into Player");
        check(!player.contains("engine.editor.materials.getAssigned") &&
              !player.contains("engine.editor.runtime.listProviders"),
              "private runtime diagnostics leaked to Player");
        check(!player.contains("engine.editor.assets.project.count") &&
              !player.contains("engine.editor.assets.project.listPage") &&
              !player.contains("engine.editor.reflection.components.listSchemas"),
              "editor methods leaked to Player");
        auto const public_methods=player.call("engine.registry.listMethods");
        check(public_methods.find("engine.registry")!=std::string::npos &&
              public_methods.find("engine.editor.scene")==std::string::npos,
              "runtime mod method inventory leaked Editor API");
        auto public_json=player.call("engine.registry.listServices");
        check(public_json.find("engine.runtime.dummy")!=std::string::npos &&
              public_json.find("engine.editor.assets.project")==std::string::npos,
              "runtime discovery leaked editor metadata");

        FakeRuntime denied;
        bind_engine_api_registry(denied,host,{ApiContext::editor,false});
        check(!denied.contains("engine.editor.assets.project.count") &&
              !denied.contains("engine.editor.assets.project.listPage"),
              "editor methods installed without grant");
        check(denied.call("engine.registry.listServices").find(
            "engine.editor.assets.project")==std::string::npos &&
              denied.call("engine.registry.listMethods").find(
                  "engine.editor.scene")==std::string::npos,
            "ungrounded editor discovery disclosed private methods");
        FakeRuntime trusted;
        std::vector<ScriptBridgeEvent> telemetry;
        ScriptBridgeScope editor_scope{ApiContext::editor,true};
        editor_scope.trace_success=true;
        editor_scope.diagnostics=[&](ScriptBridgeEvent const& event) {
            telemetry.push_back(event);
        };
        bind_engine_api_registry(trusted,host,editor_scope);
        auto const methods=trusted.call("engine.registry.listMethods");
        auto const writable=methods.find("\"method\":\"execute\"");
        check(writable!=std::string::npos &&
              methods.find("\"permission\":\"editor.entity.write\"",writable)
                  !=std::string::npos &&
              methods.find("\"granted\":false",writable)!=std::string::npos &&
              methods.find("\"expectedRevision\"",writable)!=std::string::npos,
              "method inventory omitted signature or default-deny grant");
        ScriptBridgeScope writable_scope{ApiContext::editor,true};
        writable_scope.allow_entity_writes=true;
        FakeRuntime writable_runtime;
        bind_engine_api_registry(writable_runtime,host,writable_scope);
        auto const writable_methods=writable_runtime.call(
            "engine.registry.listMethods");
        auto const granted_pos=writable_methods.find("\"method\":\"execute\"");
        check(granted_pos!=std::string::npos &&
              writable_methods.find("\"granted\":true",granted_pos)
                 !=std::string::npos,
              "method discovery failed to reflect authorized write grant");
        check(trusted.call("engine.editor.assets.project.count")=="1",
              "editor catalog count bridge failed");
        auto const page=trusted.call(
            "engine.editor.assets.project.listPage","[0]");
        check(page.find("\"path\":\"vehicles/bus.ydd\"")!=std::string::npos &&
              page.find("\"sizeBytes\":\"0\"")!=std::string::npos &&
              page.find("\"kind\":\"other\"")!=std::string::npos,
              "asset metadata page did not come from the public snapshot");
        check(trusted.call("engine.editor.assets.project.listPage","[1]")=="[]",
              "out-of-range asset page was not empty");
        bool badPage=false;
        try{trusted.call("engine.editor.assets.project.listPage","[-1]");}
        catch(std::invalid_argument const&){badPage=true;}
        check(badPage,"negative asset page accepted");
        auto const vehicle=trusted.call(
            "engine.editor.vehicles.describe","[\"17\"]");
        check(vehicle.find("\"massKg\":11000")!=std::string::npos &&
              vehicle.find("vehicles/bus.ydd")!=std::string::npos &&
              vehicle.find("engine.vehicle.rig")!=std::string::npos,
              "vehicle authoring metadata was not read from provider");
        check(trusted.call("engine.editor.materials.getAssigned","[\"17\"]")==
              "\"materials/test.ymat@m00\"","YMAT service query failed");
        auto const resolution=trusted.call("engine.editor.runtime.listProviders");
        check(resolution.find("test_renderer")!=std::string::npos &&
              resolution.find("C:/secret/private")==std::string::npos &&
              resolution.find("do-not-disclose")==std::string::npos,
              "Runtime provider diagnostics exposed private filesystem data");
        auto schemas=trusted.call("engine.editor.reflection.components.listSchemas");
        check(schemas.find("engine.test.demo")!=std::string::npos &&
              schemas.find("\"Float32\"")!=std::string::npos,
              "component schema serialization failed");
        check(trusted.call("engine.registry.listServices").find(
            "engine.editor.assets.project")!=std::string::npos,
            "trusted editor discovery missing editor service");
        bool rejected=false;
        try{trusted.call("engine.editor.assets.project.count","[42]");}
        catch(std::invalid_argument const&){rejected=true;}
        check(rejected,"arbitrary arguments accepted");
        bool traced_success=false,traced_error=false;
        for(auto const& event:telemetry) {
            if(event.capability=="engine.editor.assets.project" &&
               event.method=="count" && event.outcome=="PASS" &&
               event.args_bytes==2 && event.result_bytes==1 &&
               event.result_kind=="number" && event.result_count==1)
                traced_success=true;
            if(event.capability=="engine.editor.assets.project" &&
               event.method=="count" && event.outcome=="ERROR" &&
               event.args_bytes==4 && event.result_bytes==0)
                traced_error=true;
        }
        check(traced_success && traced_error,
              "bridge telemetry missing success/error byte metadata");
        check(detail::result_shape(
            R"([{"x":[1,2],"caption":"a,b"},{"x":[],"caption":"done"}])").second==2,
            "nested JSON summary counted nested commas as array items");

        auto new_reader=std::make_shared<AssetCatalogSnapshot>(
            std::vector<AssetRecord>{{"a","a"},{"b","b"}});
        auto plugin=host->publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","override",1,1,ApiContext::editor},
            std::shared_ptr<IAssetCatalogReader>(new_reader),true);
        check(trusted.call("engine.editor.assets.project.count")=="2",
              "V8 host bridge retained stale provider");
        plugin.reset();
        check(trusted.call("engine.editor.assets.project.count")=="1",
              "V8 host bridge did not resolve builtin fallback");

        check(detail::json_string("a\"b\n")=="\"a\\\"b\\n\"",
              "service metadata escaping regression");
        host.reset();
        rejected=false;
        try{trusted.call("engine.registry.listServices");}
        catch(std::runtime_error const&){rejected=true;}
        check(rejected,"host destroyed but stale binding still executed");
        std::cout<<"engine_api_script_bridge_smoke: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"engine_api_script_bridge_smoke: FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
