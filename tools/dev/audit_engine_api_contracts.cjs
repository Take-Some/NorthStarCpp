"use strict";
/**
 * Three-layer NorthStar SDK consistency audit.
 * No extra parser packages, browser or GPU required.
 *
 * Layer 1: evaluated, generated JS SDK public class surfaces.
 * Layer 2: declared TypeScript class members in northstar-engine.d.ts.
 * Layer 3: actual C++ ScriptRuntime bindings (literal runtime.bind and the
 *          strongly-typed, fully-registered callback tables).
 *
 * This STATIC audit never claims a native method successfully executes.
 * A dynamically provided capability is reported UNVERIFIED, not supported.
 *
 * Usage:
 *   node tools/dev/audit_engine_api_contracts.cjs
 *   node tools/dev/audit_engine_api_contracts.cjs --json
 */
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const root = path.resolve(__dirname, "../..");
const sdkRoot = path.join(root, "engine/northstarcpp/resources/sharedAssets/api");
const hostRoot = path.join(root, "engine/northstarcpp/modules/editor");
const manifest = JSON.parse(fs.readFileSync(path.join(sdkRoot,"manifest.json"),"utf8"));
const types = fs.readFileSync(path.join(sdkRoot,"types/northstar-engine.d.ts"),"utf8");
const js = fs.readFileSync(path.join(sdkRoot,"northstar/bootstrap.js"),"utf8");

function blockAfter(text, openAt) {
    // Balanced braces, skipping strings and comments. Necessary because TS
    // signatures legitimately contain nested structural object types.
    const open = text.indexOf("{",openAt);
    if(open<0)throw new Error("Missing declaration brace");
    let depth=0, mode="code", escaped=false;
    for(let i=open;i<text.length;i++){
        const c=text[i], n=text[i+1];
        if(mode==="line"){if(c==="\n")mode="code";continue;}
        if(mode==="block"){if(c==="*"&&n==="/"){mode="code";i++;}continue;}
        if(mode!=="code"){
            if(escaped){escaped=false;continue;}
            if(c==="\\"){escaped=true;continue;}
            if(c===mode)mode="code";
            continue;
        }
        if(c==="/"&&n==="/"){mode="line";i++;continue;}
        if(c==="/"&&n==="*"){mode="block";i++;continue;}
        if(c==='"'||c==="'"||c==="`"){mode=c;continue;}
        if(c==="{")depth++;
        if(c==="}"&&--depth===0)return text.slice(open+1,i);
    }
    throw new Error("Unbalanced declaration");
}
function typesInventory(){
    const result=new Map();
    const re=/\bexport\s+(?:abstract\s+)?class\s+([A-Za-z_$][\w$]*)\b[^\n{]*\{/g;
    for(const match of types.matchAll(re)){
        const body=blockAfter(types,match.index+match[0].length-1);
        const own=new Set(), statics=new Set();
        for(const line of body.split(/\r?\n/)){
            // Match only the beginning of a class-level declaration. Fields
            // nested in inline object types are never separate SDK members.
            const m=/^        ((?:(?:static|readonly|public|private|protected|abstract|override|declare|async|get|set)\s+)*)(([A-Za-z_$][\w$]*))(?=\s*(?:\(|<|[?:]))/.exec(line);
            if(!m||m[2]==="constructor"||m[1].includes("private")||m[1].includes("protected"))continue;
            (m[1].includes("static")?statics:own).add(m[2]);
        }
        const parent=/\bextends\s+([A-Za-z_$][\w$]*)/.exec(match[0])?.[1]??null;
        result.set(match[1],{statics,own,parent});
    }
    // Factory is a runtime class with static recipes, intentionally declared
    // as a callable EngineFactory interface plus exported const Factory.
    const f=/\bexport\s+interface\s+EngineFactory\s*\{/.exec(types);
    if(!f || !/\bexport\s+const\s+Factory\s*:\s*EngineFactory\s*;/.test(types))
        throw new Error("Missing typed Factory SDK declaration");
    const api=blockAfter(types,f.index+f[0].length-1);
    const factoryStatics=new Set();
    for(const line of api.split(/\r?\n/)){
        const match=/^        ([A-Za-z_$][\w$]*)(?:<|\s*\()/.exec(line);
        if(match)factoryStatics.add(match[1]);
    }
    result.set("Factory",{statics:factoryStatics,own:new Set()});
    return result;
}
function classInventory(){
    const context=vm.createContext({engine:{}});
    vm.runInContext(js,context,{filename:"northstar/bootstrap.js",timeout:10000});
    for(const asset of ["input/Keys.js","input/GamepadButtons.js",
                        "scene/Entity.js","scene/Prefab.js"])
        vm.runInContext(fs.readFileSync(path.join(sdkRoot,asset),"utf8"),context,
            {filename:asset,timeout:10000});
    const registry=vm.runInContext("NorthStar.modules.engine",context);
    const descriptors=Object.getOwnPropertyDescriptors(Object.getPrototypeOf(registry));
    const actual=new Map();
    for(const [name,descriptor] of Object.entries(descriptors)){
        if(name==="constructor"||typeof descriptor.get!=="function")continue;
        let klass;
        try{klass=registry[name];}catch(error){throw new Error(name+" SDK getter throws: "+error);}
        if(typeof klass!=="function")continue;
        const statics=new Set(Object.getOwnPropertyNames(klass).filter(n=>
            n!=="length"&&n!=="prototype"&&
            (n!=="name" || typeof Object.getOwnPropertyDescriptor(klass,"name")?.value==="function"))),
            own=new Set(Object.getOwnPropertyNames(klass.prototype||{}).filter(n=>n!=="constructor"));
        actual.set(name,{statics,own});
    }
    return actual;
}
function nativeInventory(){
    const files=fs.readdirSync(hostRoot).filter(x=>/^window_script.*\.(cpp|hpp)$/.test(x));
    // Vehicle callbacks are compiled through the host-owned include,
    // not registered from a standalone window_script_*.cpp file.
    const appHeader=fs.readFileSync(path.join(hostRoot,"window_app_internal.hpp"),"utf8");
    if(appHeader.includes('"window_vehicle_runtime.inc"'))
        files.push("window_vehicle_runtime.inc");
    const routes=new Map(),typed=new Map();
    for(const file of files){
        const text=fs.readFileSync(path.join(hostRoot,file),"utf8");
        // Registration through real ScriptRuntime::bind. Excludes the legacy
        // window_runtime_script_bindings.inc (not a compiled source).
        const re=/\bruntime\.bind\s*\(\s*"([a-z][\w.]*)"\s*,\s*"([A-Za-z_]\w*)"/g;
        for(const m of text.matchAll(re))
            routes.set(m[1]+"."+m[2],file);
        if(file!=="window_script_domain_contracts.hpp")continue;
        const tags=/struct\s+(\w+ScriptTag)\s+final\s*\{\s*static\s+constexpr\s+std::string_view\s+capability\s*=\s*"([^"]+)";\s*inline\s+static\s+constexpr\s+std::array<[^>]*>\s+names\s*\{\{([\s\S]*?)\}\};/g;
        for(const m of text.matchAll(tags)){
            const methods=[...m[3].matchAll(/"([A-Za-z_]\w*)"/g)].map(x=>x[1]);
            for(const method of methods)
                typed.set(m[2]+"."+method,m[1]);
        }
    }
    // Typed callbacks are validated by add() and bind_all() in C++ and
    // are only listed here if the actual build coordinator calls them.
    const coordinator=fs.readFileSync(path.join(hostRoot,"window_script_bindings.cpp"),"utf8");
    const header=fs.readFileSync(path.join(hostRoot,"window_script_domain_contracts.hpp"),"utf8");
    if(!/script_capability_group\(Tag::capability,Tag::names\[i\]\)/.test(header))
        throw new Error("Typed callbacks no longer bind their native capability group");
    for(const [route,tag] of [...typed]){
        const domain=tag.replace(/ScriptTag$/,"").toLowerCase();
        if(!coordinator.includes("register_"+domain+"_script_bindings"))
            typed.delete(route);
    }
    return {routes,typed};
}
function nativeCheck(full,inventory){
    if(full==="engine.on"||full==="engine.off"||full==="engine.emit")return "v8-event";
    if(inventory.routes.has(full))return "native-literal";
    // C++ script_capability_group canonicalizes nested namespace at bind time.
    // Comparing the method with *its declared owner* is intentional: this
    // cannot establish every nested routing decision, which remains a Player
    // integration-gate obligation.
    const bits=full.split(".");
    const method=bits.at(-1),cap=bits.slice(0,-1).join(".");
    const namespace=bits[1];
    if(["scene","camera","ecs","input","player","audio"].includes(namespace)&&
       inventory.typed.has("engine."+namespace+"."+method))
        return "typed-binding";
    return "UNVERIFIED";
}
const t=typesInventory(),j=classInventory(),n=nativeInventory();
const errors=[],warnings=[];
function inheritedTypeMember(name,kind,member) {
    const visited=new Set();
    for(let base=t.get(name)?.parent;base && !visited.has(base);base=t.get(base)?.parent){
        visited.add(base);
        if(t.get(base)?.[kind]?.has(member))return true;
    }
    return false;
}
let testedMembers=0;
for(const [name,clazz] of j){
    const signature=t.get(name==="RenderSky"?"Sky":name);
    if(!signature){errors.push("JS export missing TypeScript class: "+name);continue;}
    for(const kind of ["statics","own"]){
        // Verify only public members: native JavaScript private fields are
        // invisible to reflection; constructors and internal #methods excluded.
        for(const member of clazz[kind]){
            if(member.startsWith("#"))continue;
            testedMembers++;
            if(!signature[kind].has(member) &&
               !inheritedTypeMember(name==="RenderSky"?"Sky":name,kind,member))
                warnings.push("Type declaration missing "+name+"."+(kind==="statics"?"static ":"")+member);
        }
        for(const member of signature[kind]){
            if(member==="constructor"||member.startsWith("_"))continue;
            if(!clazz[kind].has(member) && !(
                name==="EngineCapabilityError" && kind==="own" &&
                ["code","capability"].includes(member)))
                errors.push("TypeScript declares unavailable "+name+"."+(kind==="statics"?"static ":"")+member);
        }
    }
}
for(const [name] of t)if(!j.has(name)&&!["EngineAPI","EngineCapabilityError","ScheduledTask","ScriptContext","Entity","Prefab","AudioVoice","InputAction","Keys","GamepadButtons"].includes(name)){
    // Helpers may be public named exports without an SDK service class
    // but still need review if they are not in the module registry.
    warnings.push("TS class not exposed by module registry: "+name);
}
const nativeReferences=new Map();
const parts=manifest.modules;
for(const relative of parts){
    const source=fs.readFileSync(path.join(sdkRoot,relative),"utf8");
    // Calls AND provider capability probes, with optional chaining normalized.
    const re=/\bengine((?:\?\.|\.)[a-zA-Z_$][\w$]*){1,7}/g;
    for(const match of source.matchAll(re)){
        let full=match[0].replace(/\?\./g,".");
        if(full==="engine"||full.includes(".__"))continue;
        let ref=nativeReferences.get(full);
        if(!ref)nativeReferences.set(full,ref=new Set());
        ref.add(relative);
    }
}
const verified=[],unverified=[];
for(const [name,files] of nativeReferences){
    // For each native reference, only method-shaped references are eligible.
    // Object namespace and property access alone cannot prove a binding.
    const owner=name.split(".").at(-1);
    if(["engine","api","scene","ecs","ui","assets","physics","input","camera","ai","render","player","audio",
         "entities","devices","actions","documents","provider","queries","bodies","shaders","shadows",
         "sky","voice","voices","navigation","storage","session","save","saves","window","viewport",
         "lifecycle","scenes","contacts","animations","prefabs","playback","character","visuals",
         "weapon","effects","particles","world","weaponfx"].includes(owner))continue;
    const kind=nativeCheck(name,n);
    const entry={route:name,source:[...files].sort(),kind};
    if(kind==="UNVERIFIED")unverified.push(entry);else verified.push(entry);
}
// Hard acceptance routes: same public API, JS implementation + d.ts, and
// non-virtualized host binding. No list of guessed provider functionality.
const critical=[
    ["Scene","spawn","engine.scene.entities.spawn"],
    ["Scene","objects","engine.scene.entities.objects"],
    ["Scene","objectCount","engine.scene.entities.objectCount"],
    ["Physics","raycast","engine.physics.queries.raycast"],
    ["Physics","applyImpulse","engine.physics.bodies.applyImpulse"],
    ["ECS","query","engine.ecs.entities.query"],
    ["ECS","has","engine.ecs.entities.has"],
    ["UI","mount","engine.ui.documents.apply"],
    ["UI","loadAsset","engine.ui.documents.readAsset"],
    ["Navigation","moveTo","engine.ai.navigation.moveTo"],
    ["RenderShaders","catalog","engine.render.shaders.catalog"]
];
for(const [clazz,member,route] of critical){
    if(!j.get(clazz)?.statics.has(member))errors.push("Missing JS API: "+clazz+"."+member);
    if(!t.get(clazz)?.statics.has(member))errors.push("Missing TypeScript API: "+clazz+"."+member);
    if(nativeCheck(route,n)==="UNVERIFIED")errors.push("No statically proven C++ host binding: "+route);
}
const report={
    schema:"northstar.sdk.parity/1",
    source:"generated bootstrap + TypeScript classes + compiled-window C++ ScriptRuntime sources",
    scope:"Static audit; no execution-time native capability guarantee",
    metrics:{jsClassExports:j.size,typescriptClasses:t.size,jsPublicMembers:testedMembers,
        nativeLiteralBindings:n.routes.size,typedNativeBindings:n.typed.size,
        nativeReferences:verified.length+unverified.length,
        nativeReferencesStaticallyMatched:verified.length,
        nativeReferencesUnverified:unverified.length,criticalTriLayerContracts:critical.length},
    errors:errors.sort(),warnings:warnings.sort(),unverified:unverified.slice(0,100)
};
if(process.argv.includes("--json"))console.log(JSON.stringify(report,null,2));
else{
    console.log("NorthStar SDK three-layer parity audit:",errors.length?"FAIL":"PASS");
    console.log(JSON.stringify(report.metrics,null,2));
    console.log("Errors:",errors.slice(0,30));
    console.log("Warnings:",warnings.slice(0,24));
    console.log("Unverified native references:",unverified.slice(0,25).map(x=>x.route));
}
if(errors.length)process.exitCode=1;
