"use strict";
const assert = require("node:assert/strict");
const scan = require("../tools/dev/engine_api_contract_scanner.cjs");
const audit = require("../tools/dev/audit_engine_api_contracts.cjs");
let passed = 0;
function test(name, run) { run(); passed++; console.log("PASS " + name); }
const emptyInventory = () => ({routes: new Map(), typed: new Map(), hostMethods: new Map()});
function references(source, file) {
    const result = new Map();
    for (const ref of scan.engineReferences(source).refs) {
        if (!result.has(ref.route)) result.set(ref.route, []);
        result.get(ref.route).push({...ref, file});
    }
    return result;
}

test("same-line declarations preserve methods named get/set and nested type boundaries", () => {
    const d = scan.declarations(`declare module "engine" {
        export interface Base { readonly alive:boolean; }
        export interface Shape extends Base { root:{id:number; position:{x:number;y:number}}; destroy():number; }
        export class Inventory {
            readonly disposed:boolean; readonly revision:number;
            static get<T extends {value:number}>(id:T):{nested:string}; static set(id:number):void;
            get value():number; set value(next:number);
            private hidden():void; protected guarded:number;
        }
    }`);
    assert.deepEqual([...d.get("Inventory").own], ["disposed", "revision", "value"]);
    assert.deepEqual([...d.get("Inventory").statics], ["get", "set"]);
    assert.deepEqual([...scan.inheritedMembers(d, "Shape", "own")].sort(), ["alive", "destroy", "root"]);
    assert.equal(d.get("Shape").kind, "interface");
});

test("comments, strings, regexes, and qualified engine properties are not global native calls", () => {
    const source = [
        '// engine.comment.fake()', '/* engine.block.fake() */',
        'const message="engine.message.fake()";', 'const pattern=/engine.regex.fake\\(\\)/;',
        'NorthStar.modules.engine.Keys.R;', 'other.engine.method();',
        'engine.scene.entities.spawn();', 'engine?.physics?.queries?.raycast?.();'
    ].join("\n");
    assert.deepEqual(scan.engineReferences(source).refs.map(ref => ref.route), ["engine.scene.entities.spawn", "engine.physics.queries.raycast"]);
});

test("executable template interpolation and computed literal routes remain visible", () => {
    const source = '`diagnostic engine.fake ${engine.scene.entities.objects()} ${`nested ${engine["physics"].queries.raycast()}`}`';
    assert.deepEqual(scan.engineReferences(source).refs.map(ref => ref.route), ["engine.scene.entities.objects", "engine.physics.queries.raycast"]);
});

test("regex statements after control parentheses do not invent calls", () => {
    const refs = scan.engineReferences('if (ready) /engine.fake.method/.test(text); engine.events.real();').refs;
    assert.deepEqual(refs.map(ref => ref.route), ["engine.events.real"]);
});

test("generic bridge calls retain their concrete native target", () => {
    const refs = scan.engineReferences('engine.call("engine.scripting","hasMethod","engine.audio.voices","pauseVoice"); engine.call(namespace, method);').refs;
    assert.deepEqual(refs.map(ref => ref.route), ["engine.scripting.hasMethod", "engine.call.<dynamic>"]);
});

test("native bindings require executable code and literal registration arguments", () => {
    const found = audit.bindingCalls(`
        // runtime.bind("engine.fake","comment",callback);
        const char* text=R"TEXT(runtime.bind("engine.fake","string",callback);)TEXT";
        runtime.bind("engine.real", "method", callback);
        runtime.bind(dynamicNamespace, "unknown", callback);
    `);
    assert.deepEqual([...found.keys()], ["engine.real.method"]);
});

test("literal registration tables bind only the iterated key", () => {
    const source = `for(auto const& entry:std::array<std::pair<char const*,Level>,2>{{
        {"info",Level::info},{"warn",Level::warn}}}) {
        runtime.bind("engine.logger",entry.first,handler);
    }`;
    assert.deepEqual([...audit.bindingCalls(source).keys()], ["engine.logger.info", "engine.logger.warn"]);
    assert.equal(audit.bindingCalls(source.replace("entry.first", "another.first")).size, 0);
});

test("disabled and unknown preprocessor branches cannot prove native bindings", () => {
    const source = `
        #if 0
        runtime.bind("engine.fake","disabled",callback);
        #include "disabled_bindings.inc"
        #else
        runtime.bind("engine.real","enabled",callback);
        #endif
        #if OPTIONAL_PROVIDER
        runtime.bind("engine.fake","unknownConfiguration",callback);
        #else
        runtime.bind("engine.fake","alsoUnknown",callback);
        #endif
    `;
    assert.deepEqual([...audit.bindingCalls(source).keys()], ["engine.real.enabled"]);
    assert.deepEqual(audit.includedFiles(source), []);
});

test("include discovery excludes comments and unrelated strings", () => {
    const source = `/*
        #include "unused_bindings.inc"
        */
        const char* note="#include \\"fake_bindings.inc\\"";
        #include "active_bindings.inc"
    `;
    assert.deepEqual(audit.includedFiles(source), ["active_bindings.inc"]);
});

test("typed native grouping proves exact namespaces and rejects unknown grammar", () => {
    const source = `std::string_view script_capability_group(std::string_view capability,std::string_view method) noexcept {
        if(capability=="engine.scene") {
            if(method=="spawn" || method=="destroy")return "engine.scene.entities";
            return "engine.scene.transforms";
        }
        return capability;
    }`;
    const resolve = scan.capabilityGroup(source);
    const inventory = emptyInventory();
    inventory.typed.set(resolve("engine.scene", "spawn") + ".spawn", {kind: "typed-binding"});
    assert.ok(audit.nativeCheck("engine.scene.entities.spawn", inventory));
    assert.equal(audit.nativeCheck("engine.scene.transforms.spawn", inventory), null);
    assert.throws(() => scan.capabilityGroup(source.replace('return capability;', 'return capability + ".extra";')), /Expected ;/);
});

test("capability tables are literal contracts, not arbitrary strings", () => {
    const source = `class Capabilities { static #routes=Object.freeze({
        "physics.sweepSphereChannel":Object.freeze(["engine.physics.queries","sweepSphereChannel"])
    }); }`;
    const parsed = audit.capabilityRoutes(source);
    assert.equal(parsed.get("physics.sweepSphereChannel").route, "engine.physics.queries.sweepSphereChannel");
    assert.throws(() => audit.capabilityRoutes(source.replace('"sweepSphereChannel"]', 'methodName]')), /literal namespace\/method tuple/);
});

test("a guarded optional call stays optional rather than being reported bound", () => {
    const route = "engine.physics.queries.sweepSphereChannel", key = "physics.sweepSphereChannel", file = "physics/physics.js";
    const source = 'function sweep(){Capabilities.require("physics.sweepSphereChannel"); return engine.physics.queries.sweepSphereChannel();}';
    const result = audit.classifyReferences(references(source, file), emptyInventory(), new Map([[file, source]]), new Map([[key, {route}]]));
    assert.equal(result.verified.length, 0);
    assert.equal(result.optional.length, 1);
    assert.equal(result.unverified.length, 0);
    assert.equal(result.optional[0].availability, "not registered by the compiled host");
});

test("unknown methods, missing guards, wrong capability routes, and new call sites remain unresolved", () => {
    const route = "engine.physics.queries.sweepSphereChannel", key = "physics.sweepSphereChannel", file = "physics/physics.js";
    const source = 'function sweep(){Capabilities.require("physics.sweepSphereChannel"); return engine.physics.queries.sweepSphereChannel();}';
    const variants = [
        {source: source.replace('Capabilities.require("physics.sweepSphereChannel");', ""), file, route},
        {source: source.replace("engine.physics.queries.sweepSphereChannel", "engine.physics.queries.typo"), file, route},
        {source, file: "other.js", route},
        {source, file, route: "engine.physics.queries.typo"}
    ];
    for (const variant of variants) {
        const result = audit.classifyReferences(references(variant.source, variant.file), emptyInventory(), new Map([[variant.file, variant.source]]), new Map([[key, {route: variant.route}]]));
        assert.equal(result.optional.length, 0);
        assert.equal(result.unverified.length, 1);
    }
});

test("delegated optional guards must be adjacent and consult the same capability", () => {
    const route = "engine.particles.emit", file = "particles/particles.js", capabilities = new Map([["particles.emit", {route}]]);
    const source = `class Particles {
        static available(effect){return Capabilities.has("particles.emit");}
        static emit(effect){if(!Particles.available(effect))throw new Error("unavailable");return Boolean(engine.particles.emit(effect));}
    }`;
    const classify = text => audit.classifyReferences(references(text, file), emptyInventory(), new Map([[file, text]]), capabilities);
    assert.equal(classify(source).optional.length, 1);
    for (const text of [
        source.replace('throw new Error("unavailable");', '{}'),
        source.replace('return Capabilities.has("particles.emit");', 'return true;'),
        source.replace('if(!Particles.available(effect))', 'if(false)'),
        source.replace('return Boolean(engine', 'if(false){} return Boolean(engine')
    ]) assert.equal(classify(text).unverified.length, 1);
});

test("namespace references cannot satisfy callable method contracts", () => {
    const inventory = emptyInventory(); inventory.routes.set("engine.scene.entities.spawn", {kind: "native-literal"});
    const alias = audit.classifyReferences(references('const scene=engine.scene.entities;', "test.js"), inventory, new Map(), new Map());
    assert.equal(alias.namespaces.length, 1);
    const call = audit.classifyReferences(references('engine.scene.entities();', "test.js"), inventory, new Map(), new Map());
    assert.equal(call.unverified.length, 1);
    for (const source of ['engine.scene.entities[method]();', 'engine.scene.entities?.[method]?.();']) {
        const computed = audit.classifyReferences(references(source, "test.js"), inventory, new Map(), new Map());
        assert.equal(computed.unverified.length, 1);
        assert.equal(computed.namespaces.length, 0);
    }
});

console.log(`PASS: ${passed} SDK contract scanner regressions`);
