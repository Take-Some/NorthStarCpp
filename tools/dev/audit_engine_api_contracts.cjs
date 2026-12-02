"use strict";
/**
 * Three-layer NorthStar SDK audit: evaluated JS, declared TypeScript, and
 * source-proven Windows host bindings. No extra parser packages or GPU.
 * Optional extension contracts are separate from registered native methods.
 * Usage: node tools/dev/audit_engine_api_contracts.cjs [--json]
 */
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const scan = require("./engine_api_contract_scanner.cjs");

const CRITICAL = [
    ["Scene", "spawn", "engine.scene.entities.spawn"],
    ["Scene", "objects", "engine.scene.entities.objects"],
    ["Scene", "objectCount", "engine.scene.entities.objectCount"],
    ["Physics", "raycast", "engine.physics.queries.raycast"],
    ["Physics", "applyImpulse", "engine.physics.bodies.applyImpulse"],
    ["ECS", "query", "engine.ecs.entities.query"],
    ["ECS", "has", "engine.ecs.entities.has"],
    ["UI", "mount", "engine.ui.documents.apply"],
    ["UI", "loadAsset", "engine.ui.documents.readAsset"],
    ["Navigation", "moveTo", "engine.ai.navigation.moveTo"],
    ["Navigation", "stop", "engine.ai.navigation.stop"],
    ["Navigation", "isMoving", "engine.ai.navigation.isMoving"],
    ["Navigation", "setGroup", "engine.ai.navigation.setGroup"],
    ["Navigation", "getGroup", "engine.ai.navigation.getGroup"],
    ["Navigation", "removeFromGroup", "engine.ai.navigation.removeFromGroup"],
    ["Navigation", "disbandGroup", "engine.ai.navigation.disbandGroup"],
    ["Navigation", "status", "engine.ai.navigation.status"],
    ["RenderShaders", "catalog", "engine.render.shaders.catalog"]
];

function surface(klass) {
    return {
        statics: new Set(Object.getOwnPropertyNames(klass).filter(name =>
            !["length", "prototype"].includes(name) &&
            (name !== "name" || typeof Object.getOwnPropertyDescriptor(klass, "name")?.value === "function"))),
        own: new Set(Object.getOwnPropertyNames(klass.prototype || {}).filter(name => name !== "constructor"))
    };
}

function classInventory(js, sdkRoot) {
    const context = vm.createContext({engine: {}});
    vm.runInContext(js, context, {filename: "northstar/bootstrap.js", timeout: 10000});
    for (const asset of ["input/Keys.js", "input/GamepadButtons.js", "scene/Entity.js", "scene/Prefab.js"])
        vm.runInContext(fs.readFileSync(path.join(sdkRoot, asset), "utf8"), context, {filename: asset, timeout: 10000});
    const registry = vm.runInContext("NorthStar.modules.engine", context), classes = new Map();
    for (const [name, descriptor] of Object.entries(Object.getOwnPropertyDescriptors(Object.getPrototypeOf(registry)))) {
        if (name === "constructor" || typeof descriptor.get !== "function") continue;
        const value = registry[name];
        if (typeof value === "function") classes.set(name, surface(value));
    }
    const helpers = new Map();
    for (const property of ["explosions", "fire", "weather", "decals", "particles"])
        helpers.set("VFX." + property, {own: surface(registry.VFX[property]).statics});
    // Inspect the actual returned-object class without invoking native spawn.
    const source = fs.readFileSync(path.join(sdkRoot, "scene/Prefab.js"), "utf8"), list = scan.tokens(source);
    const at = list.findIndex((token, i) => token.value === "class" && list[i + 1]?.value === "PrefabInstance");
    if (at < 0) throw new Error("Missing prefab instance implementation");
    const open = list.findIndex((token, i) => i > at && token.value === "{");
    const end = scan.matching(list, open);
    const klass = vm.runInContext("(" + source.slice(list[at].start, list[end].end) + ")", context, {timeout: 1000});
    helpers.set("PrefabInstance", {own: surface(klass).own});
    return {classes, helpers};
}

function bindingCalls(source) {
    const list = scan.tokens(scan.activeCpp(source), {cpp: true}), routes = new Map();
    for (let i = 0; i < list.length; i++) {
        if (list[i].value !== "runtime" || list[i + 1]?.value !== "." || list[i + 2]?.value !== "bind" || list[i + 3]?.value !== "(") continue;
        if (list[i + 4]?.kind === "string" && list[i + 5]?.value === "," && list[i + 6]?.kind === "string")
            routes.set(list[i + 4].value + "." + list[i + 6].value, {kind: "native-literal", start: list[i].start});
    }
    // Literal range-for tables, such as logger levels, count only when the
    // loop body binds its actual key variable. Unrelated strings do not count.
    for (let i = 0; i < list.length; i++) {
        if (list[i].value !== "for" || list[i + 1]?.value !== "(") continue;
        const close = scan.matching(list, i + 1), header = list.slice(i + 2, close);
        const colon = header.findIndex(token => token.value === ":");
        if (colon < 1 || list[close + 1]?.value !== "{") continue;
        const variable = header[colon - 1].value;
        const keys = header.filter((token, k) => token.kind === "string" && header[k - 1]?.value === "{" && header[k + 1]?.value === ",").map(token => token.value);
        if (!keys.length) continue;
        const body = list.slice(close + 2, scan.matching(list, close + 1));
        for (let k = 0; k < body.length; k++) {
            if (body[k].value !== "runtime" || body[k + 1]?.value !== "." || body[k + 2]?.value !== "bind" || body[k + 3]?.value !== "(" || body[k + 4]?.kind !== "string" || body[k + 5]?.value !== "," || body[k + 6]?.value !== variable || body[k + 7]?.value !== "." || body[k + 8]?.value !== "first") continue;
            for (const key of keys) routes.set(body[k + 4].value + "." + key, {kind: "native-table", start: body[k].start});
        }
    }
    return routes;
}

function tokenText(source) {
    return scan.tokens(source).map(token => token.kind === "string" ? JSON.stringify(token.value) : token.value).join(" ");
}

function includedFiles(source) {
    const list = scan.tokens(scan.activeCpp(source), {cpp: true}), names = [];
    for (let i = 0; i < list.length; i++)
        if (list[i].value === "#" && list[i + 1]?.value === "include" && list[i + 2]?.kind === "string" && /^[A-Za-z_][\w]*\.inc$/.test(list[i + 2].value))
            names.push(list[i + 2].value);
    return names;
}

function methodBody(source, className, method) {
    const list = scan.tokens(source);
    const at = list.findIndex((token, i) => token.value === "class" && list[i + 1]?.value === className);
    if (at < 0) return null;
    const open = list.findIndex((token, i) => i > at && token.value === "{");
    const end = scan.matching(list, open);
    for (let i = open + 1; i < end; i++) {
        if (list[i].value === method && list[i + 1]?.value === "(") {
            const close = scan.matching(list, i + 1);
            if (list[close + 1]?.value === "{") return list.slice(close + 2, scan.matching(list, close + 1));
        }
        if (["{", "(", "["].includes(list[i].value)) i = scan.matching(list, i);
    }
    return null;
}

function precedingThrowGuard(list, delegate, argument) {
    // An adjacent guard is required, not a matching condition elsewhere.
    let i = list.length - 1;
    if (list[i]?.value === "(" && list[i - 1]?.value === "Boolean") i -= 2;
    if (list[i--]?.value !== "return" || list[i--]?.value !== ";" || list[i]?.value !== ")") return false;
    let depth = 1; i--;
    for (; i >= 0; i--) {
        if (list[i].kind === "string" || list[i].kind === "regexp") continue;
        if (list[i].value === ")") depth++;
        if (list[i].value === "(" && --depth === 0) break;
    }
    if (i < 3 || list[i - 1]?.kind !== "identifier" || list[i - 2]?.value !== "new" || list[i - 3]?.value !== "throw") return false;
    const condition = ["if", "(", "!", delegate, ".", "available", "(", argument, ")", ")"];
    const actual = list.slice(i - 3 - condition.length, i - 3).map(token => token.value);
    return actual.length === condition.length && actual.every((value, k) => value === condition[k]);
}

function nativeInventory(root) {
    const engineRoot = path.join(root, "engine/northstarcpp"), hostRoot = path.join(engineRoot, "modules/editor");
    const read = name => fs.readFileSync(path.join(hostRoot, name), "utf8");
    const cmake = fs.readFileSync(path.join(engineRoot, "CMakeLists.txt"), "utf8").replace(/#[^\n]*/g, "");
    const player = /add_executable\(northstarcpp_player\b([^)]*)\)/.exec(cmake)?.[1];
    if (!player) throw new Error("Missing compiled Player source list");
    const files = new Map(), pending = [...player.matchAll(/\bmodules\/editor\/(window_script\w*\.cpp)\b/g)].map(match => match[1]);
    if (!pending.includes("window_script_bindings_host.cpp")) throw new Error("Player no longer compiles host bindings");
    const app = read("window_app_internal.hpp"), host = scan.activeCpp(read("window_script_bindings_host.cpp"));
    const hostTokens = scan.tokens(host, {cpp: true}).map(token => token.value).join(" ");
    if (includedFiles(app).includes("window_vehicle_runtime.inc") && /\bconfigure_vehicle_bindings\s*\(\s*runtime\s*\)/.test(hostTokens)) pending.push("window_vehicle_runtime.inc");
    while (pending.length) {
        const file = pending.pop();
        if (files.has(file)) continue;
        const source = read(file); files.set(file, source);
        // Only includes reached from compiled binders are evidence. A legacy
        // file merely present in the directory cannot establish a route.
        pending.push(...includedFiles(source));
    }
    const routes = new Map(), typed = new Map(), hostMethods = new Map();
    for (const [file, source] of files)
        for (const [route, evidence] of bindingCalls(source))
            routes.set(route, {...evidence, file, line: source.slice(0, evidence.start).split("\n").length});
    const header = scan.activeCpp(read("window_script_domain_contracts.hpp")), groups = scan.capabilityGroup(header);
    const coordinator = scan.tokens(scan.activeCpp(read("window_script_bindings.cpp")), {cpp: true}).map(token => token.value).join(" ");
    const headerCode = scan.tokens(header, {cpp: true}).map(token => token.value).join(" ");
    if (!/script_capability_group\s*\(\s*Tag\s*::\s*capability\s*,\s*Tag\s*::\s*names\s*\[\s*i\s*\]\s*\)/.test(headerCode)) throw new Error("Typed callbacks no longer bind their native group");
    const list = scan.tokens(header, {cpp: true});
    for (let i = 0; i < list.length; i++) {
        if (list[i].value !== "struct" || !/ScriptTag$/.test(list[i + 1]?.value ?? "") || list[i + 2]?.value !== "final" || list[i + 3]?.value !== "{") continue;
        const tag = list[i + 1].value, end = scan.matching(list, i + 3), body = list.slice(i + 4, end);
        const capAt = body.findIndex(token => token.value === "capability"), capability = body[capAt + 2];
        if (body[capAt + 1]?.value !== "=" || capability?.kind !== "string") throw new Error("Unsupported typed capability: " + tag);
        const namesAt = body.findIndex(token => token.value === "names");
        if (body[namesAt + 1]?.value !== "{") throw new Error("Unsupported typed names: " + tag);
        const methods = body.slice(namesAt + 2, scan.matching(body, namesAt + 1)).filter(token => token.kind === "string").map(token => token.value);
        const domain = tag.replace(/ScriptTag$/, "").toLowerCase();
        if (!new RegExp("\\bregister_" + domain + "_script_bindings\\s*\\(\\s*runtime\\b").test(coordinator)) continue;
        const implementation = files.get("window_script_" + domain + "_bindings.cpp");
        const implementationCode = implementation && scan.tokens(scan.activeCpp(implementation), {cpp: true}).map(token => token.value).join(" ");
        if (!implementationCode || !/\.\s*bind_all\s*\(\s*runtime\s*\)/.test(implementationCode)) throw new Error("Typed domain is not bound completely: " + domain);
        for (const method of methods) typed.set(groups(capability.value, method) + "." + method, {kind: "typed-binding", file: "window_script_domain_contracts.hpp", tag});
        i = end;
    }
    const v8Source = fs.readFileSync(path.join(engineRoot, "modules/scripting/v8/v8.cpp"), "utf8");
    const bootstrap = /static\s+char\s+const\s+bootstrap\[\]\s*=\s*R"NSJS\(([\s\S]*?)\)NSJS"/.exec(v8Source)?.[1];
    if (!bootstrap) throw new Error("Missing V8 host bootstrap");
    const context = vm.createContext({__northstar_native: () => { throw new Error("Audit must not invoke a provider"); }});
    vm.runInContext(bootstrap, context, {timeout: 1000});
    for (const [name, descriptor] of Object.entries(vm.runInContext("Object.getOwnPropertyDescriptors(engine)", context)))
        if (typeof descriptor.value === "function") hostMethods.set("engine." + name, {kind: "v8-host", file: "modules/scripting/v8/v8.cpp"});
    const scripting = fs.readFileSync(path.join(engineRoot, "modules/host/scripting.cpp"), "utf8");
    const intrinsic = scan.tokens(scripting, {cpp: true}).map(token => token.kind === "string" ? JSON.stringify(token.value) : token.value).join(" ");
    if (/bool is_method_query \( std :: string_view capability , std :: string_view method \) noexcept \{ return capability == "engine.scripting" && method == "hasMethod" ; \}/.test(intrinsic) &&
        /if \( is_method_query \( capability , method \) \) \{[\s\S]*?output = supports_method \( query \. first \. c_str \( \) , query \. second \. c_str \( \) \) \? "true" : "false" ;/.test(intrinsic))
        hostMethods.set("engine.scripting.hasMethod", {kind: "host-intrinsic", file: "modules/host/scripting.cpp", entrypoint: "handle_host_call"});
    return {routes, typed, hostMethods, files};
}

function nativeCheck(route, inventory) {
    return inventory.routes.get(route) ?? inventory.typed.get(route) ?? inventory.hostMethods.get(route) ?? null;
}

function capabilityRoutes(source) {
    const list = scan.tokens(source), result = new Map();
    const start = list.findIndex((token, i) => token.value === "#" && list[i + 1]?.value === "routes" && list[i + 2]?.value === "=");
    if (start < 0) return result;
    const open = list.findIndex((token, i) => i > start && token.value === "{"), end = scan.matching(list, open);
    for (let i = open + 1; i < end; i++) {
        if (list[i].kind !== "string" || list[i + 1]?.value !== ":") continue;
        const key = list[i].value; let k = i + 2;
        if (list[k]?.value === "Object" && list[k + 1]?.value === "." && list[k + 2]?.value === "freeze" && list[k + 3]?.value === "(") k += 4;
        if (list[k]?.value !== "[" || list[k + 1]?.kind !== "string" || list[k + 2]?.value !== "," || list[k + 3]?.kind !== "string" || list[k + 4]?.value !== "]") throw new Error("Capability route must be a literal namespace/method tuple: " + key);
        result.set(key, {route: list[k + 1].value + "." + list[k + 3].value, start: list[i].start});
    }
    return result;
}

const OPTIONAL = new Map([
    ["engine.physics.queries.sweepSphereChannel", {capability: "physics.sweepSphereChannel", file: "physics/physics.js", guard: "require"}],
    ["engine.particles.emit", {capability: "particles.emit", file: "particles/particles.js", delegate: "Particles", argument: "effect"}],
    ["engine.assets.files.open", {capability: "assets.open", file: "assets/assets.js", delegate: "Assets", argument: "kind"}],
    ["engine.audio.voices.pauseVoice", {capability: "audio.pauseVoice", probeOnly: true}]
]);

function optionalEvidence(route, references, sources, capabilities) {
    const contract = OPTIONAL.get(route);
    if (!contract || capabilities.get(contract.capability)?.route !== route) return null;
    for (const ref of references) {
        if (ref.capability === contract.capability && ref.file === "core/capabilities.js") continue;
        if (contract.probeOnly || ref.file !== contract.file || !ref.call) return null;
        const source = sources.get(ref.file), previous = scan.tokens(source.slice(0, ref.start));
        const before = previous.map(token => token.kind === "string" ? JSON.stringify(token.value) : token.value).join(" ");
        if (contract.guard === "require") {
            const guard = "Capabilities . require ( " + JSON.stringify(contract.capability) + " ) ;";
            if (!before.endsWith(guard + " return")) return null;
        } else {
            if (!precedingThrowGuard(previous, contract.delegate, contract.argument)) return null;
            const available = methodBody(source, contract.delegate, "available");
            if (!available) return null;
            const ending = available.slice(-8).map(token => token.kind === "string" ? JSON.stringify(token.value) : token.value).join(" ");
            if (ending !== "return Capabilities . has ( " + JSON.stringify(contract.capability) + " ) ;") return null;
        }
    }
    return {kind: "optional-extension", capability: contract.capability,
        availability: "not registered by the compiled host", guard: contract.probeOnly ? "capability query only" : contract.file,
        runtimeRequirement: "host-backed hasMethod query; guarded unavailable behavior is tested separately"};
}

function classifyReferences(references, inventory, sources, capabilities) {
    const verified = [], optional = [], namespaces = [], unverified = [];
    const allRoutes = [...inventory.routes.keys(), ...inventory.typed.keys(), ...inventory.hostMethods.keys()];
    for (const [route, refs] of references) {
        const entry = {route, source: [...new Set(refs.map(ref => ref.file))].sort()}, native = nativeCheck(route, inventory);
        if (native) { verified.push({...entry, ...native}); continue; }
        if (refs.every(ref => !ref.call && !ref.probe && !ref.capability) && allRoutes.some(name => name.startsWith(route + "."))) {
            namespaces.push({...entry, kind: "namespace"}); continue;
        }
        const extension = optionalEvidence(route, refs, sources, capabilities);
        if (extension) optional.push({...entry, ...extension}); else unverified.push({...entry, kind: "UNVERIFIED"});
    }
    return {verified, optional, namespaces, unverified};
}

function audit(root = path.resolve(__dirname, "../..")) {
    const sdkRoot = path.join(root, "engine/northstarcpp/resources/sharedAssets/api");
    const manifest = JSON.parse(fs.readFileSync(path.join(sdkRoot, "manifest.json"), "utf8"));
    const types = fs.readFileSync(path.join(sdkRoot, "types/northstar-engine.d.ts"), "utf8");
    const js = fs.readFileSync(path.join(sdkRoot, "northstar/bootstrap.js"), "utf8");
    const sources = new Map(manifest.modules.map(relative => [relative, fs.readFileSync(path.join(sdkRoot, relative), "utf8").replace(/\r\n/g, "\n")]));
    if (js !== [...sources.values()].join("")) throw new Error("NorthStar SDK bootstrap is stale. Run: python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api");
    const t = scan.declarations(types), {classes: j, helpers} = classInventory(js, sdkRoot), n = nativeInventory(root);
    const factory = t.get("EngineFactory");
    if (!factory || !/\bexport\s+const\s+Factory\s*:\s*EngineFactory\s*;/.test(types)) throw new Error("Missing typed Factory SDK declaration");
    t.set("Factory", {kind: "const", own: new Set(), statics: factory.own, parents: [], memberTypes: new Map()});
    const errors = [], warnings = [];
    let testedMembers = 0, helperMembers = 0;
    for (const [name, clazz] of j) {
        const typeName = name === "RenderSky" ? "Sky" : name, signature = t.get(typeName);
        if (!signature) { errors.push("JS export missing TypeScript class: " + name); continue; }
        for (const kind of ["statics", "own"]) {
            const available = scan.inheritedMembers(t, typeName, kind);
            for (const member of clazz[kind]) {
                testedMembers++;
                if (!available.has(member)) warnings.push("Type declaration missing " + name + "." + (kind === "statics" ? "static " : "") + member);
            }
            for (const member of signature[kind]) {
                if (member === "constructor" || member.startsWith("_")) continue;
                if (!clazz[kind].has(member) && !(name === "EngineCapabilityError" && kind === "own" && ["code", "capability"].includes(member)))
                    errors.push("TypeScript declares unavailable " + name + "." + (kind === "statics" ? "static " : "") + member);
            }
        }
    }
    for (const [name, signature] of t)
        if (signature.kind === "class" && !j.has(name) && !["EngineAPI", "EngineCapabilityError", "ScheduledTask", "ScriptContext", "Entity", "Prefab", "AudioVoice", "InputAction", "Keys", "GamepadButtons"].includes(name))
            warnings.push("TS class not exposed by module registry: " + name);
    for (const [access, actual] of helpers) {
        const typeName = access.startsWith("VFX.") ? t.get("VFX")?.memberTypes.get(access.slice(4)) : "PrefabInstance", signature = t.get(typeName);
        if (!signature || signature.kind !== "interface") { errors.push("Missing type-only helper interface: " + access); continue; }
        const declared = scan.inheritedMembers(t, typeName, "own");
        for (const member of actual.own) { helperMembers++; if (!declared.has(member)) errors.push("Helper declaration missing " + typeName + "." + member); }
        for (const member of declared) if (!actual.own.has(member)) errors.push("Helper declaration unavailable " + typeName + "." + member);
    }
    const references = new Map();
    let ignoredTextOccurrences = 0, ignoredQualifiedOccurrences = 0;
    function add(ref) { if (!references.has(ref.route)) references.set(ref.route, []); references.get(ref.route).push(ref); }
    for (const [file, source] of sources) {
        const {refs, tokens} = scan.engineReferences(source);
        for (const ref of refs) if (!ref.route.includes(".__")) add({...ref, file});
        const starts = new Set(tokens.filter(token => token.kind === "identifier" && token.value === "engine").map(token => token.start));
        for (const match of source.matchAll(/\bengine(?:\?\.|\.)[A-Za-z_$]/g)) {
            if (!starts.has(match.index)) ignoredTextOccurrences++;
            else if (!refs.some(ref => ref.start === match.index)) ignoredQualifiedOccurrences++;
        }
    }
    const capabilities = capabilityRoutes(sources.get("core/capabilities.js"));
    for (const [capability, ref] of capabilities) add({...ref, capability, file: "core/capabilities.js", probe: true, call: false});
    const classified = classifyReferences(references, n, sources, capabilities);
    for (const ref of classified.unverified) errors.push("No static binding or guarded optional contract: " + ref.route);
    for (const [clazz, member, route] of CRITICAL) {
        if (!j.get(clazz)?.statics.has(member)) errors.push("Missing JS API: " + clazz + "." + member);
        if (!t.get(clazz)?.statics.has(member)) errors.push("Missing TypeScript API: " + clazz + "." + member);
        if (!nativeCheck(route, n)) errors.push("No statically proven C++ host binding: " + route);
    }
    return {
        schema: "northstar.sdk.parity/1", source: "generated SDK + lexical TypeScript contracts + compiled Player sources and active includes",
        scope: "Static contract evidence; optional routes are not provider availability guarantees",
        metrics: {jsClassExports: j.size, typescriptClasses: [...t.values()].filter(value => value.kind === "class").length,
            jsPublicMembers: testedMembers, helperInterfaces: helpers.size, helperMembers,
            nativeLiteralBindings: [...n.routes.values()].filter(value => value.kind === "native-literal").length,
            nativeTableBindings: [...n.routes.values()].filter(value => value.kind === "native-table").length, typedNativeBindings: n.typed.size,
            nativeReferences: classified.verified.length + classified.optional.length + classified.unverified.length,
            nativeReferencesStaticallyMatched: classified.verified.length, nativeReferencesOptional: classified.optional.length,
            nativeReferencesUnverified: classified.unverified.length, nativeNamespaceReferences: classified.namespaces.length,
            ignoredNativeTextOccurrences: ignoredTextOccurrences, ignoredQualifiedEngineOccurrences: ignoredQualifiedOccurrences,
            criticalTriLayerContracts: CRITICAL.length},
        errors: errors.sort(), warnings: warnings.sort(), optional: classified.optional, unverified: classified.unverified
    };
}

if (require.main === module) {
    const report = audit();
    if (process.argv.includes("--json")) console.log(JSON.stringify(report, null, 2));
    else {
        console.log("NorthStar SDK three-layer parity audit:", report.errors.length ? "FAIL" : "PASS");
        console.log(JSON.stringify(report.metrics, null, 2));
        console.log("Errors:", report.errors); console.log("Warnings:", report.warnings);
        console.log("Guarded optional native contracts:", report.optional.map(entry => entry.route));
    }
    if (report.errors.length) process.exitCode = 1;
}
module.exports = {audit, bindingCalls, includedFiles, nativeInventory, nativeCheck, capabilityRoutes, optionalEvidence, classifyReferences};
