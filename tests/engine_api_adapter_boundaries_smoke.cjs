// SDK architecture gate: only the owning adapter may access native engine.*.
// Run: node tests/engine_api_adapter_boundaries_smoke.cjs
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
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

function stripLiteralsAndComments(source) {
    let output = "";
    let state = "code";
    for (let i = 0; i < source.length; ++i) {
        const ch = source[i], next = source[i + 1];
        if (state === "code") {
            if (ch === "/" && next === "/") { state = "line"; output += "  "; ++i; continue; }
            if (ch === "/" && next === "*") { state = "block"; output += "  "; ++i; continue; }
            if (ch === "'" || ch === '"' || ch === "`") {
                state = ch; output += " "; continue;
            }
            output += ch;
        } else if (state === "line") {
            if (ch === "\n") { state = "code"; output += "\n"; }
            else output += " ";
        } else if (state === "block") {
            if (ch === "*" && next === "/") { state = "code"; output += "  "; ++i; }
            else output += ch === "\n" ? "\n" : " ";
        } else {
            if (ch === "\\") { output += "  "; ++i; continue; }
            if (ch === state) { state = "code"; output += " "; }
            else output += ch === "\n" ? "\n" : " ";
        }
    }
    return output;
}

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
    const allowed = new Set(ownership[relative] ?? []);
    const source = stripLiteralsAndComments(fs.readFileSync(filename,"utf8"));
    scanned++;
    const references = /(?<![\w$.])engine\s*(?:\?\.|\.)\s*([A-Za-z_$][\w$]*)/g;
    for (const match of source.matchAll(references)) {
        providerCalls++;
        if (!allowed.has(match[1])) {
            const line = source.slice(0, match.index).split("\n").length;
            violations.push(`${relative}:${line}: engine.${match[1]} is not owned here`);
        }
    }
    if (/\bglobalThis\s*\.\s*engine\s*(?:\?\.|\.)/.test(source))
        violations.push(`${relative}: native globalThis.engine bypass`);
    // Manifest fragments must be SDK adapters/services. Standalone project
    // gameplay roots are not allowed to quietly become new native providers.
    if (!compiled.has(relative) && ownership[relative] !== undefined)
        violations.push(`${relative}: provider owner not listed in manifest`);
}
assert.deepEqual(violations, [], "Cross-domain native calls:\n" + violations.join("\n"));
console.log(`PASS SDK adapter boundaries: ${scanned} scripts, ${providerCalls} native calls, no cross-domain bypass`);
