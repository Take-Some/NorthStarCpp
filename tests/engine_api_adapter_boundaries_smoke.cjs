// SDK architecture gate: only the owning adapter may access native engine.*.
// Run: node tests/engine_api_adapter_boundaries_smoke.cjs
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const scan = require("../tools/dev/engine_api_contract_scanner.cjs");
const base = path.resolve(__dirname, "../engine/northstarcpp/resources/sharedAssets/api");

// These are native-provider owners, not gameplay modules. A subsystem may
// own multiple native namespaces only when it is the explicit adapter.
const ownership = Object.freeze({
    "assets/assets.js": ["assets"],
    "audio/audio.js": ["audio"],
    "camera/camera.js": ["camera"],
    "character/services.js": ["character"],
    // Read-only platform capability detection deliberately probes across APIs.
    "core/capabilities.js": ["ecs", "physics", "audio", "particles", "weaponfx", "assets"],
    "core/storage.js": ["storage"],
    "ecs/ecs.js": ["ecs"],
    "events/events.js": ["on", "off", "emit"],
    "input/input.js": ["input"],
    "logging/logger.js": ["logger"],
    "navigation/navigation.js": ["ai"],
    "particles/particles.js": ["particles", "weaponfx"],
    "physics/physics.js": ["physics"],
    "player/player.js": ["player"],
    "rendering/rendering.js": ["render"],
    "rendering/shaders.js": ["render"],
    "rendering/shadows.js": ["render"],
    "scene/scene.js": ["scene"],
    "session/session.js": ["session"],
    "sky/sky.js": ["render"],
    "ui/service.js": ["ui"],
    "vehicle/vehicle.js": ["vehicle"],
    "vfx/vfx.js": ["vfx"]
});

function checkOwnership(relative, source) {
    const allowed = new Set(ownership[relative] ?? []);
    const parsed = scan.engineReferences(source);
    const violations = [];
    for (const reference of parsed.refs) {
        // Only the capability inspector owns the reserved, read-only query.
        // Do not grant it arbitrary access to the generic native dispatcher.
        const discovery = relative === "core/capabilities.js" &&
            ((reference.route === "engine.scripting.hasMethod" && reference.call) ||
             (reference.route === "engine.call" && reference.probe && !reference.call));
        if (!discovery && !allowed.has(reference.route.split(".")[1]))
            violations.push(`${relative}:${reference.line}: ${reference.route} is not owned here`);
    }
    for (let i = 0; i < parsed.tokens.length - 2; ++i) {
        const token = parsed.tokens[i];
        if (token.kind === "identifier" && token.value === "globalThis" &&
            [".", "?."].includes(parsed.tokens[i + 1]?.value) &&
            parsed.tokens[i + 2]?.value === "engine")
            violations.push(`${relative}: native globalThis.engine bypass`);
    }
    return {violations, references:parsed.refs.length};
}

// Exercise the boundary itself: discovery must not become a dispatcher bypass.
assert.deepEqual(checkOwnership("core/capabilities.js",
    'typeof engine.call; engine.call("engine.scripting","hasMethod",namespace,method);').violations, []);
for (const source of [
    'engine.call("engine.scene.entities","destroy","101");',
    'engine.call(namespace, method);',
    'const invoke = engine.call;',
    '`diagnostic ${engine.scene.entities.destroy("101")}`'
]) assert.notEqual(checkOwnership("core/script.js", source).violations.length, 0);
assert.notEqual(checkOwnership("core/capabilities.js",
    'engine.call("engine.scripting","execute",source);').violations.length, 0);
assert.notEqual(checkOwnership("core/capabilities.js",
    'engine.call(namespace, method);').violations.length, 0);

function files(dir) {
    const result = [];
    for (const entry of fs.readdirSync(dir, {withFileTypes:true})) {
        const full = path.join(dir, entry.name);
        if (entry.isDirectory()) result.push(...files(full));
        else if (entry.isFile() && entry.name.endsWith(".js"))
            result.push(full);
    }
    return result;
}

const violations = [];
let scanned = 0, providerCalls = 0;
const compiled = new Set(JSON.parse(fs.readFileSync(path.join(base,"manifest.json"),"utf8")).modules);
for (const filename of files(base)) {
    const relative = path.relative(base, filename).split(path.sep).join("/");
    if (relative === "northstar/bootstrap.js") continue; // generated output, not a second owner
    const source = fs.readFileSync(filename,"utf8");
    const checked = checkOwnership(relative, source);
    scanned++;
    providerCalls += checked.references;
    violations.push(...checked.violations);
    // Manifest fragments must be SDK adapters/services. Standalone project
    // gameplay roots are not allowed to quietly become new native providers.
    if (!compiled.has(relative) && ownership[relative] !== undefined)
        violations.push(`${relative}: provider owner not listed in manifest`);
}
assert.deepEqual(violations, [], "Cross-domain native calls:\n" + violations.join("\n"));
console.log(`PASS SDK adapter boundaries: ${scanned} scripts, ${providerCalls} native calls, no cross-domain bypass`);
