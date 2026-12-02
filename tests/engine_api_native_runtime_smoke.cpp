// Execute the embedded SDK through the real V8 provider and host dispatcher.
// No renderer, project scene, asset conversion, or interactive window is used.
#include <northstarcpp/embedded_script_api.hpp>
#include <northstarcpp/scripting.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void require(bool value, char const* message) {
    if(!value)throw std::runtime_error(message);
}

void expect(northstarcpp::ScriptRuntime& runtime, std::string_view source,
            std::string_view expected, char const* message) {
    auto const actual=runtime.evaluate(source,"<native-sdk-regression>");
    if(actual!=expected)
        throw std::runtime_error(std::string(message)+": expected "+
            std::string(expected)+", received "+actual);
}

void bootstrap(northstarcpp::ScriptRuntime& runtime) {
    auto const* source=northstarcpp::embedded_api::find("scripts/northstar/bootstrap.js");
    require(source!=nullptr,"Compiled SDK bootstrap is missing");
    runtime.evaluate(source->source,source->virtual_path);
    runtime.evaluate(R"JS(
import { API, Script, Time, Events, SkyWeatherAudio } from "@northstar/engine";
globalThis.sdk={API,Script,Time,Events,SkyWeatherAudio};
globalThis.hasNative=(namespace,method)=>
    engine.call("engine.scripting","hasMethod",namespace,method);
)JS","<native-sdk-imports>");
}

void expect_weather_lifetime(northstarcpp::ScriptRuntime& runtime) {
    expect(runtime,R"JS((()=>{
        const stats=sdk.Events.stats();
        return sdk.SkyWeatherAudio.status().installed && stats.subscribers===2 &&
            stats.byEvent.update===1 && stats.byEvent.stop===1;
    })())JS","true","Bootstrap did not own exactly its weather update/stop subscriptions");
}

void native_discovery(northstarcpp::ScriptRuntime& runtime) {
    expect(runtime,"hasNative('engine.scripting','hasMethod')","true",
        "Host discovery is not available through the provider ABI");
    bool reserved=false;
    try {
        runtime.bind("engine.scripting","hasMethod",[](std::string_view){return "true";});
    } catch(std::invalid_argument const&) { reserved=true; }
    require(reserved,"A project binding replaced host capability discovery");
    runtime.unbind("engine.scripting","hasMethod");
    expect(runtime,"hasNative('engine.scripting','hasMethod')","true",
        "Unbind removed intrinsic capability discovery");
    expect(runtime,R"JS((()=>{
        const invalid=[[],[1,"get"],["engine.physics",null],
            ["physics","raycast"],["engine.","raycast"],
            ["engine..physics","raycast"],["engine.physics",""],
            ["engine.physics","a.b"],["engine.physics","raycast",0],
            ["engine.physics","x".repeat(97)]];
        return invalid.every(args=>{
            try {engine.call("engine.scripting","hasMethod",...args);return false;}
            catch(error){return String(error).includes("string identifiers");}
        });
    })())JS","true","Malformed native discovery arguments were accepted");

    // A callable proxy is not proof of a registered native method.
    expect(runtime,"typeof engine.physics.queries.sweepSphere","\"function\"",
        "The fixture is not using the real dynamic namespace bridge");
    expect(runtime,"sdk.API.capabilities.has('physics.sweepSphere')","false",
        "Unbound proxy method was reported as available");
    expect(runtime,R"JS([
        "physics.sweepSphereChannel","particles.emit","assets.open",
        "audio.pauseVoice","constructor","__proto__"
    ].every(name=>!sdk.API.capabilities.has(name)))JS","true",
        "Absent or inherited capabilities were reported as available");

    int calls=0;
    runtime.bind("engine.physics","sweepSphere",[&](std::string_view args){
        ++calls; require(args=="[4,5]","Legacy physics bridge changed arguments");
        return "7";
    });
    expect(runtime,"sdk.API.capabilities.has('physics.sweepSphere')","true",
        "Nested discovery missed the legacy binding alias");
    require(calls==0,"Discovery executed the operation being queried");
    expect(runtime,"engine.physics.queries.sweepSphere(4,5)","7",
        "Discovery and invocation resolved different native routes");
    runtime.bind("engine.physics","sweepSphere",[&](std::string_view){++calls;return "8";});
    expect(runtime,"engine.physics.queries.sweepSphere(4,5)","8",
        "Replacing a native binding retained its old callback");
    runtime.bind("engine.physics.queries","sweepSphere",[&](std::string_view){++calls;return "9";});
    expect(runtime,"engine.physics.queries.sweepSphere(4,5)","9",
        "Exact nested binding did not precede its legacy alias");
    runtime.unbind("engine.physics.queries","sweepSphere");
    expect(runtime,"engine.physics.queries.sweepSphere(4,5)","8",
        "Revoking the exact binding did not restore the legacy route");
    runtime.unbind("engine.physics","sweepSphere");
    expect(runtime,"sdk.API.capabilities.has('physics.sweepSphere')","false",
        "Revoked method remained cached as available");
    require(calls==4,"Native capability probes invoked a physics operation");

    int state_calls=0;
    runtime.bind("engine.render.sky","state",[&](std::string_view){++state_calls;return "{}";});
    expect(runtime,"hasNative('engine.sky','state')","true",
        "Discovery missed a canonical method migration");
    require(state_calls==0,"Migration discovery invoked the native state getter");
    runtime.unbind("engine.render.sky","state");
    expect(runtime,"hasNative('engine.sky','state')","false",
        "Canonical migration remained available after revocation");

    int voice_checks=0;
    runtime.bind("engine.audio.voices","supportsVoices",[&](std::string_view){++voice_checks;return "false";});
    expect(runtime,"sdk.API.capabilities.has('audio.voices')","false",
        "Registered audio bridge overrode the provider's missing voice ABI");
    runtime.bind("engine.audio.voices","supportsVoices",[&](std::string_view){++voice_checks;return "true";});
    expect(runtime,"sdk.API.capabilities.has('audio.voices')","true",
        "Available audio voice ABI was not reported");
    runtime.unbind("engine.audio.voices","supportsVoices");
    expect(runtime,"sdk.API.capabilities.has('audio.voices')","false",
        "Revoked audio support getter remained available");
    require(voice_checks==2,"Audio support was called without a registered getter");
    std::cout<<"PASS native discovery: absent, bound, replaced, revoked, aliases, reserved query\n";
}

void ecs_queries(northstarcpp::ScriptRuntime& runtime) {
    expect(runtime,"!sdk.API.ecs.available('queryMany') && !sdk.API.ecs.available('query') && "
        "!sdk.API.ecs.available('constructor')","true",
        "ECS discovery accepted an absent method or inherited name");
    int many_calls=0;
    runtime.bind("engine.ecs.entities","queryMany",[&](std::string_view args){
        ++many_calls;
        require(args==R"(["northstar.name","northstar.position"])",
            "ECS multi-query did not forward the exact component names");
        return R"(["11","22"])";
    });
    expect(runtime,"sdk.API.ecs.available('queryMany') && !sdk.API.ecs.available('query')",
        "true","ECS discovery did not reflect a queryMany-only provider");
    require(many_calls==0,"ECS discovery performed a query");
    expect(runtime,"globalThis.ecsFast=sdk.API.ecs.query(['Name','Position']);ecsFast.join(',')",
        "\"11,22\"","ECS required the fallback query when queryMany was available");
    expect(runtime,"Object.isFrozen(ecsFast)","true","ECS multi-query returned mutable IDs");
    require(many_calls==1,"ECS multi-query crossed the native boundary more than once");

    runtime.unbind("engine.ecs.entities","queryMany");
    int query_calls=0;
    runtime.bind("engine.ecs.entities","query",[&](std::string_view args){
        ++query_calls;
        if(args==R"(["northstar.name"])")return std::string(R"(["11","22","33"])");
        require(args==R"(["northstar.position"])",
            "ECS fallback did not forward the exact component name");
        return std::string(R"(["22","33","44"])");
    });
    expect(runtime,"!sdk.API.ecs.available('queryMany') && sdk.API.ecs.available('query')",
        "true","ECS discovery retained a revoked multi-query method");
    expect(runtime,"globalThis.ecsFallback=sdk.API.ecs.query(['Name','Position']);ecsFallback.join(',')",
        "\"22,33\"","ECS fallback did not intersect stable entity IDs");
    expect(runtime,"Object.isFrozen(ecsFallback)","true","ECS fallback returned mutable IDs");
    require(query_calls==2 && many_calls==1,
        "ECS fallback made unexpected native calls or invoked a revoked proxy");

    runtime.unbind("engine.ecs.entities","query");
    expect(runtime,R"JS((()=>{
        if(sdk.API.ecs.available("query") || sdk.API.ecs.available("queryMany") ||
           sdk.API.ecs.available("constructor"))return false;
        try {sdk.API.ecs.query(["Name","Position"]);return false;}
        catch(error){return error.name==="EngineCapabilityError" &&
            error.code==="CAPABILITY_UNAVAILABLE" && error.capability==="ecs.query";}
    })())JS","true","Revoked ECS methods did not produce the capability error contract");
    require(query_calls==2 && many_calls==1,"Failed ECS discovery invoked a retired binding");
    std::cout<<"PASS ECS discovery: queryMany-only provider, intersection fallback, revocation\n";
}

void script_service_discovery(northstarcpp::ScriptRuntime& runtime) {
    // CTest selects the existing fixture for engine.scene and engine.fixture.
    // Its fail operation throws if invoked; querying supports must not invoke it.
    expect(runtime,"hasNative('engine.fixture','answer')","true",
        "Selected script-service methods were invisible to discovery");
    expect(runtime,"engine.fixture.answer()","42",
        "Selected script service was not used for invocation");
    expect(runtime,"hasNative('engine.fixture','missing')","false",
        "Unsupported script-service method was reported as available");
    expect(runtime,"hasNative('engine.scene','fail')","true",
        "Discovery executed the script-service fail operation");

    int fallbacks=0;
    runtime.bind("engine.scene","objectCount",[&](std::string_view){++fallbacks;return "7";});
    expect(runtime,"hasNative('engine.scene.entities','objectCount')","true",
        "Nested discovery did not resolve a selected legacy script service");
    require(fallbacks==0,"Service discovery invoked the host fallback");
    expect(runtime,"engine.scene.entities.objectCount()","73",
        "Selected legacy service override lost precedence");
    runtime.bind("engine.scene.entities","objectCount",[](std::string_view){return "9";});
    expect(runtime,"engine.scene.entities.objectCount()","9",
        "Exact nested host binding did not precede a legacy service alias");
    runtime.unbind("engine.scene.entities","objectCount");
    expect(runtime,"engine.scene.entities.objectCount()","73",
        "Revoked nested binding hid the selected legacy service");
    require(fallbacks==2,"Native method discovery ran a script-service fallback");
    runtime.unbind("engine.scene","objectCount");
    std::cout<<"PASS script-service discovery: supports, overrides, fallback precedence\n";
}

void sdk_lifetimes(northstarcpp::ScriptRuntime& runtime) {
    // The full bootstrap owns weather update/stop subscriptions. End that
    // engine lifetime first and verify its cleanup, then isolate the scripts'
    // ownership against an empty subscription baseline.
    runtime.emit_event("stop");
    expect(runtime,"!sdk.SkyWeatherAudio.status().installed && sdk.Events.stats().subscribers===0",
        "true","Native stop did not release bootstrap-owned weather subscriptions");
    runtime.evaluate(R"JS(
import { API, Script, Time, Events } from "@northstar/engine";
globalThis.baseSubscribers=Events.stats().subscribers;
globalThis.observed={start:0,update:0,after:0,every:0,pulse:0,cleanup:0,badDestroy:0};
class Faulty extends Script {
    start(){this.listen("native.pulse",()=>{throw new Error("fixture callback failure");});}
    onDestroy(){observed.badDestroy++;}
}
class Healthy extends Script {
    start(){
        observed.start++;
        this.listen("native.pulse",()=>observed.pulse++);
        this.after(0.5,()=>observed.after++);
        this.every(0.1,()=>observed.every++);
        const cleanup=()=>observed.cleanup++;
        this.own(cleanup);this.own(cleanup);
    }
    update(){observed.update++;}
}
globalThis.faulty=API.Factory.script(Faulty);
globalThis.healthy=API.Factory.create("script",{Type:Healthy});
)JS","<native-sdk-lifetimes>");
    runtime.emit_event("start");
    runtime.emit_event("update","1.25");
    expect(runtime,"observed.start===1 && observed.update===1 && observed.after===1 && "
        "observed.every===8 && observed.pulse===0 && observed.cleanup===0 && observed.badDestroy===0",
        "true",
        "Real V8 script timers mishandled a long frame");
    expect(runtime,"sdk.Time.delta","1.25","Simulation clock did not receive the native delta");
    runtime.emit_event("native.pulse");
    expect(runtime,"!faulty.installed && healthy.installed && observed.pulse===1 && observed.badDestroy===1",
        "true","A failing owned listener blocked or uninstalled another script");
    runtime.emit_event("stop");
    auto const stopped=runtime.evaluate("({healthyInstalled:healthy.installed,"
        "faultyInstalled:faulty.installed,cleanup:observed.cleanup,"
        "baseline:baseSubscribers,stats:sdk.Events.stats(),delta:sdk.Time.delta})");
    expect(runtime,"!healthy.installed && observed.cleanup===1 && sdk.Events.stats().subscribers===0",
        "true",("Native stop leaked subscriptions or repeated resource cleanup: "+stopped).c_str());
    runtime.emit_event("update","0.5");
    runtime.emit_event("native.pulse");
    expect(runtime,"observed.update===1 && observed.after===1 && observed.every===8 && observed.pulse===1",
        "true","A disposed script received native events or timer callbacks");

    runtime.evaluate(R"JS(
import { API, Script } from "@northstar/engine";
class Reloading extends Script {
    start(){this.listen("native.reload",()=>{
        this.uninstall();this.install();throw new Error("old installation error");
    });}
}
globalThis.reloading=API.Factory.script(Reloading);
const make=descriptor=>descriptor;
const old=API.Factory.register("project.native_ownership",make);
old.dispose();
globalThis.currentRecipe=API.Factory.register("project.native_ownership",make);
if(old.dispose()!==false || API.Factory.create("project.native_ownership",{value:42}).value!==42)
    throw new Error("Old factory owner removed its replacement");
)JS","<native-sdk-reinstallation>");
    runtime.emit_event("start");
    runtime.emit_event("native.reload");
    expect(runtime,"reloading.installed","true",
        "Old callback error retired a replacement installation");
    runtime.emit_event("stop");
    expect(runtime,"!reloading.installed && currentRecipe.dispose() && sdk.Events.stats().subscribers===0",
        "true","Reinstalled script or factory registration leaked ownership");

    runtime.evaluate("globalThis.releaseOld=sdk.Time.attach();void 0;");
    runtime.emit_event("stop");
    expect(runtime,"sdk.Events.stats().subscribers","0",
        "Native stop retained manual clock subscriptions");
    runtime.evaluate("globalThis.releaseNew=sdk.Time.attach();void 0;");
    expect(runtime,"releaseOld()","false","Old clock token retained ownership after stop");
    runtime.emit_event("update","0.25");
    expect(runtime,"sdk.Time.delta===0.25 && releaseNew() && !releaseNew() && sdk.Events.stats().subscribers===0",
        "true","Stale clock release detached the replacement clock");
    std::cout<<"PASS embedded SDK: Factory, Events, Script, timers, stop, reinstallation, clock ownership\n";
}
}

int main() {
    try {
        northstarcpp::ScriptingOptions options;
        options.timeout_ms=5000;
        northstarcpp::ScriptRuntime runtime(options);
        require(runtime.provider_name().find("V8")!=std::string::npos,
            "This regression requires the real V8 scripting provider");
        bootstrap(runtime);
        expect_weather_lifetime(runtime);
        native_discovery(runtime);
        ecs_queries(runtime);
        script_service_discovery(runtime);
        sdk_lifetimes(runtime);
        runtime.bind("engine.physics","raycast",[](std::string_view){return "null";});
        runtime.reset();
        expect(runtime,"typeof observed","\"undefined\"","Runtime reset retained old script globals");
        bootstrap(runtime);
        expect(runtime,"sdk.API.capabilities.has('physics.raycast')","true",
            "Runtime reset lost a still-registered native binding");
        runtime.unbind("engine.physics","raycast");
        expect(runtime,"sdk.API.capabilities.has('physics.raycast')","false",
            "New runtime context retained a revoked native capability");
        expect_weather_lifetime(runtime);
        runtime.emit_event("stop");
        expect(runtime,"sdk.Events.stats().subscribers","0",
            "Fresh runtime stop retained stale script subscriptions");
        std::cout<<"PASS runtime reset: clean script context and live native discovery\n";
        return 0;
    } catch(std::exception const& error) {
        std::cerr<<"FAIL native SDK runtime: "<<error.what()<<'\n';
        return 1;
    }
}
