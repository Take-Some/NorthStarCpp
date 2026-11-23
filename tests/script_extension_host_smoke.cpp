#include <northstarcpp/script_extension_service.hpp>
#include <northstarcpp/player_mod_host.hpp>
#include <northstarcpp/player_mod_manifest.hpp>
#include <map>
#include <stdexcept>
#include <iostream>
#include <vector>
#include <string>

namespace northstarcpp {
struct ScriptRuntime::State {};
namespace {
struct Simulated {
    std::string source;
    std::vector<std::string> events;
};
std::map<ScriptRuntime const*,Simulated> active;
}
ScriptRuntime::ScriptRuntime(ScriptingOptions)
    :state_(std::make_unique<State>()) {active[this]={};}
ScriptRuntime::~ScriptRuntime(){active.erase(this);}
std::string ScriptRuntime::provider_name() const {return "mock-v8";}
std::string ScriptRuntime::provider_version() const {return "1";}
std::string ScriptRuntime::evaluate(std::string_view source,
                                    std::string_view) {
    if(source=="invalid syntax")
        throw std::runtime_error("Compiled extension failed");
    active.at(this).source=std::string(source);
    return "null";
}
std::string ScriptRuntime::evaluate_file(std::filesystem::path const&) {
    throw std::logic_error("Extension host must never access OS files");
}
std::string ScriptRuntime::evaluate_asset(
    AssetStore const&,std::string const&) {
    throw std::logic_error("Extension host must use VFS read callback");
}
void ScriptRuntime::bind(std::string,std::string,ScriptHandler){}
void ScriptRuntime::unbind(std::string_view,std::string_view){}
std::string ScriptRuntime::emit_event(std::string_view name,
                                      std::string_view payload) {
    active.at(this).events.emplace_back(name);
    if(name=="northstar.editor.scene.changed" &&
       active.at(this).source=="throw-on-event")
        throw std::runtime_error("Mod event handler failed");
    if(payload.empty())throw std::invalid_argument("Empty event payload");
    return "null";
}
void ScriptRuntime::reset(){}
}
static void expect(bool value,char const* message) {
    if(!value)throw std::runtime_error(message);
}
int main() {
 try {
    using namespace northstarcpp;
    using namespace northstarcpp::script_extensions;
    std::map<std::string,std::string> source{
       {"scripts/extensions/weather/main.js","weather-v1"},
       {"scripts/extensions/vehicles/main.js","throw-on-event"}
    };
    int bound=0;
    Host host([&](std::string const& path) {
        auto found=source.find(path);
        if(found==source.end())throw std::runtime_error("VFS: not found");
        return found->second;
    },[&](northstarcpp::ScriptRuntime&,Manifest const& spec) {
        ++bound;
        expect(!spec.editor_metadata_read ||
               spec.id=="weather","Unexpected capability grant");
    });
    Manifest weather{"weather","1.0","scripts/extensions/weather/main.js",true};
    Manifest vehicle{"vehicles","1.0","scripts/extensions/vehicles/main.js",false};
    expect(host.load(weather),"Initial extension load");
    expect(!host.load(weather),"Unchanged source must not reload");
    expect(bound==1 && active.size()==1,"Independent context not retained");
    expect(host.list()[0].generation==1 &&
           host.list()[0].editor_metadata_read,"Initial status");
    expect(host.load(vehicle) && active.size()==2,
           "Second extension isolated");
    auto events=host.dispatchEvent("northstar.editor.scene.changed",
                                   "{\"revision\":\"3\"}");
    expect(events.size()==2,"Both event handlers must run");
    bool weatherOk=false,vehicleFailed=false;
    for(auto const& event:events) {
        if(event.id=="weather")weatherOk=event.delivered;
        if(event.id=="vehicles")vehicleFailed=!event.delivered;
    }
    expect(weatherOk && vehicleFailed,
           "Failing extension blocked healthy one");
    source[weather.entry]="invalid syntax";
    bool rejected=false;
    try{host.load(weather);}catch(std::runtime_error const&){rejected=true;}
    expect(rejected && host.list().size()==2 && active.size()==2 &&
           host.list()[1].generation==1,
           "Invalid hot reload did not preserve old context");
    source[weather.entry]="weather-v2";
    expect(host.load(weather),"Changed source must reload");
    expect(host.list()[1].generation==2 && active.size()==2,
           "Atomic hot reload didn't replace isolated generation");
    // A changed permission grant must replace the V8 realm even when
    // script bytes are unchanged. A missing resource scope is rejected.
    auto raised=weather;
    raised.editor_entity_write=true;
    bool invalidGrant=false;
    try{host.load(raised);}catch(std::invalid_argument const&){
        invalidGrant=true;
    }
    expect(invalidGrant,"Write grant without stable actor ID accepted");
    raised.allowed_entity_id=17;
    expect(host.load(raised),"Explicit write grant did not replace realm");
    expect(host.list()[1].generation==3 &&
           host.list()[1].editor_entity_write,
           "Write-granted realm metadata incorrect");
    raised.allowed_entity_id=18;
    expect(host.load(raised),"Changing actor allowlist failed to reset realm");
    expect(host.list()[1].generation==4,
           "Changed actor authorization reused old V8 realm");
    // When a manifest reduces permissions, an invalid replacement must
    // NOT keep the previously authorized writable context alive.
    source[weather.entry]="invalid syntax";
    rejected=false;
    try{host.load(weather);}catch(std::runtime_error const&){rejected=true;}
    expect(rejected && host.list().size()==1 && active.size()==1 &&
           host.list()[0].id=="vehicles",
           "Failed permission downgrade retained privileged extension");
    source[weather.entry]="weather-v3";
    expect(host.load(weather),"Cannot recover after failed permission downgrade");
    expect(host.list()[1].generation==1 &&
           !host.list()[1].editor_entity_write,
           "Reload must begin a new least-privilege generation");
    rejected=false;
    try{host.load({"weather","1.0","scripts/extensions/../main.js",true});}
    catch(std::invalid_argument const&){rejected=true;}
    expect(rejected,"Path traversal accepted");
    rejected=false;
    try{host.load({"weather","1.0","scripts/extensions/vehicles/main.js",true});}
    catch(std::invalid_argument const&){rejected=true;}
    expect(rejected,"Cross-extension VFS entry accepted");
    rejected=false;
    try{host.dispatchEvent("northstar.editor.scene.changed",
                           std::string(70000,'x'));}
    catch(std::invalid_argument const&){rejected=true;}
    expect(rejected,"Unbounded event payload accepted");
    expect(host.unload("vehicles") && !host.unload("vehicles"),
           "Extension unload failed");
    expect(active.size()==1 && host.list().size()==1,
           "Extension unload leaked old context");
    host.clear();
    expect(active.empty() && host.list().empty(),"Extension host teardown");
    // Engine lifecycle service, separate from Script Console, owns
    // per-project VFS reads, reconciliation and revocation.
    ProjectService service([](ScriptRuntime&,Manifest const&) {});
    auto vfs=[&](std::string const& path) {
        auto found=source.find(path);
        if(found==source.end())throw std::runtime_error("VFS: not found");
        return found->second;
    };
    service.mount("project-a","read-only",Host::ReadSource(vfs));
    auto initial=service.reconcile({weather,vehicle});
    expect(initial.updated==2 && initial.installed.size()==2 &&
           active.size()==2,"ProjectService did not start isolated mods");
    auto unchanged=service.reconcile({weather,vehicle});
    expect(unchanged.updated==0 &&
           unchanged.installed.size()==2,"ProjectService reloaded unchanged mods");
    source[weather.entry]="invalid syntax";
    auto hotFailure=service.reconcile({weather,vehicle});
    expect(hotFailure.rejected.size()==1 &&
           hotFailure.installed.size()==2 && active.size()==2,
           "Same-scope hot reload failure lost healthy mod generation");
    source[weather.entry]="weather-recovered";
    auto recovered=service.reconcile({weather});
    expect(recovered.updated==1 && recovered.installed.size()==1 &&
           recovered.installed.front().id=="weather" &&
           active.size()==1,"Manifest reconciliation failed to remove stale mods");
    bool duplicateIndex=false;
    try{service.reconcile({weather,weather});}
    catch(std::invalid_argument const&){duplicateIndex=true;}
    expect(duplicateIndex && service.list().empty() && active.empty(),
           "Duplicate manifest did not fail closed");
    service.reconcile({weather});
    service.mount("project-a","write-grant-changed",Host::ReadSource(vfs));
    expect(service.list().empty() && active.empty(),
           "ProjectService retained V8 realms after permission policy change");
    service.reconcile({weather});
    service.mount("project-b","write-grant-changed",Host::ReadSource(vfs));
    expect(service.list().empty() && active.empty(),
           "ProjectService retained realms after project change");
    service.reconcile({weather});
    service.revoke();
    expect(service.list().empty() && active.empty(),
           "ProjectService revoke did not dispose mod realms");
    // Dependencies execute in topological order even if listed backwards.
    auto dependent=weather;
    dependent.dependencies={"vehicles"};
    auto withDependency=service.reconcile({dependent,vehicle});
    expect(withDependency.installed.size()==2 &&
           withDependency.audit.size()==2 &&
           withDependency.rejected.empty(),
           "Dependent extension was not resolved with the prerequisite");
    auto disabled=vehicle;
    disabled.enabled=false;
    auto blocked=service.reconcile({dependent,disabled});
    expect(blocked.installed.empty() &&
           blocked.rejected.size()==1 &&
           blocked.rejected.front().id=="weather" &&
           !blocked.audit.at(1).enabled &&
           active.empty(),
           "Disabling a prerequisite left dependent V8 realms active");
    auto missing=service.reconcile({dependent});
    expect(missing.installed.empty() && missing.rejected.size()==1,
           "Missing dependency was not rejected");
    auto cyclic=vehicle;
    cyclic.dependencies={"weather"};
    bool cycleRejected=false;
    try {service.reconcile({dependent,cyclic});}
    catch(std::invalid_argument const&) {cycleRejected=true;}
    expect(cycleRejected && service.list().empty() && active.empty(),
           "Dependency cycle failed to revoke all extension realms");
    bool invalidDependency=false;
    try {Host::check_manifest(Manifest{
        "a","1","scripts/extensions/a/main.js",false,false,false,
        0,{},{},{"a"}});}
    catch(std::invalid_argument const&) {invalidDependency=true;}
    expect(invalidDependency,"Self-dependency passed manifest validation");
    // The Player Mod Host is separate from Editor and rejects every authoring
    // permission, even when VFS code or extension ID is otherwise valid.
    auto runtimeRegistry=std::make_shared<api::EngineApiRegistry>();
    unsigned playerBindings=0;
    player_mods::PlayerModHost playerHost(runtimeRegistry,
        [&](ScriptRuntime&,Manifest const&,player_mods::Permissions const& grant) {
            ++playerBindings;
            expect(grant.scene_read && !grant.entity_write,
                   "Unexpected Player gameplay capability");
        });
    playerHost.mount("game","runtime-v1",Host::ReadSource(vfs));
    auto gameplay=weather;
    gameplay.editor_metadata_read=false;
    gameplay.editor_entity_write=false;
    gameplay.editor_component_write=false;
    gameplay.allowed_entity_id=0;
    gameplay.allowed_component_type.clear();
    gameplay.allowed_component_field.clear();
    auto gameReport=playerHost.reconcile({
        {gameplay,{true,false,false}}});
    expect(gameReport.scripts.installed.size()==1 &&
           gameReport.grants.size()==1 && playerBindings==1,
           "Player-only V8 host did not isolate runtime mod");
    expect(playerHost.dispatch("northstar.player.tick","{}").size()==1,
           "Player gameplay event was not delivered");
    bool editorEventDenied=false;
    try {playerHost.dispatch("northstar.editor.scene.changed","{}");}
    catch(std::invalid_argument const&) {editorEventDenied=true;}
    expect(editorEventDenied,"Editor events leaked into Player Mod Host");
    auto forbidden=gameplay;
    forbidden.editor_metadata_read=true;
    bool editorGrantDenied=false;
    try {playerHost.reconcile({{forbidden,{true,false,false}}});}
    catch(std::invalid_argument const&) {editorGrantDenied=true;}
    expect(editorGrantDenied && playerHost.list().empty(),
           "Player Host failed closed on Editor authorization");
    playerHost.shutdown();
    auto const index=player_mods::parse_index(R"({
        "schema":"northstar.player.mods.v1",
        "extensions":[
          {"id":"weather","version":"1.0",
           "entry":"scripts/extensions/weather/main.js","enabled":true,
           "permissions":["game.scene.read","game.input.read"]},
          {"id":"vehicles","version":"1.0",
           "entry":"scripts/extensions/vehicles/main.js","enabled":true,
           "dependencies":["weather"],"permissions":["game.scene.read"]}
        ]})");
    expect(index.size()==2 && index.at(1).source.dependencies.size()==1 &&
           index.at(0).permissions.input_read,
           "Player manifest parsing failed");
    bool deniedEditor=false;
    try {
        (void)player_mods::parse_index(R"({
            "schema":"northstar.player.mods.v1",
            "extensions":[{"id":"weather","version":"1.0",
              "permissions":["editor.entity.write"]}]})");
    }catch(std::invalid_argument const&) {deniedEditor=true;}
    expect(deniedEditor,"Player manifest accepted Editor capability");
    std::cout<<"script_extension_host_smoke: PASS\n";
    return 0;
 }catch(std::exception const& e){
    std::cerr<<"script_extension_host_smoke: FAIL "<<e.what()<<"\n";
    return 1;
 }
}
