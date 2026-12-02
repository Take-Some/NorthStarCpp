"use strict";
// Run the real parity audit against an isolated copy of the SDK and native
// declarations. Never modify the working tree or launch a Player/native host.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const {spawnSync} = require("node:child_process");

const root = path.resolve(__dirname, "..");
const sdkRelative = "engine/northstarcpp/resources/sharedAssets/api";
const hostRelative = "engine/northstarcpp/modules/editor";
const auditRelative = "tools/dev/audit_engine_api_contracts.cjs";
const scannerRelative = "tools/dev/engine_api_contract_scanner.cjs";
const gateRelative = "tests/engine_api_three_layer_parity_smoke.cjs";
const fixture = fs.mkdtempSync(path.join(os.tmpdir(), "northstar-sdk-parity-"));

function copy(relative) {
    const target = path.join(fixture, relative);
    fs.mkdirSync(path.dirname(target), {recursive:true});
    fs.copyFileSync(path.join(root, relative), target);
}
function audit() {
    const result = spawnSync(process.execPath, [path.join(fixture, auditRelative), "--json"], {
        cwd:fixture, encoding:"utf8", timeout:30000
    });
    if (result.error) throw result.error;
    return result;
}
function gate() {
    const result = spawnSync(process.execPath, [path.join(fixture, gateRelative)], {
        cwd:fixture, encoding:"utf8", timeout:30000
    });
    if (result.error) throw result.error;
    return result;
}
function expectFresh() {
    const result = audit();
    assert.equal(result.status, 0, result.stderr || result.stdout);
    const report = JSON.parse(result.stdout);
    assert.deepEqual(report.errors, []);
    const checkedGate = gate();
    assert.equal(checkedGate.status, 0, checkedGate.stderr || checkedGate.stdout);
}
function expectStale() {
    const result = audit();
    assert.notEqual(result.status, 0, "A stale generated SDK must fail the audit");
    assert.match(result.stderr, /NorthStar SDK bootstrap is stale/);
    const checkedGate = gate();
    assert.notEqual(checkedGate.status, 0, "CTest parity gate must execute the audit");
    assert.match(checkedGate.stderr, /NorthStar SDK bootstrap is stale/);
}

try {
    const sdkRoot = path.join(fixture, sdkRelative);
    const manifest = JSON.parse(fs.readFileSync(path.join(root, sdkRelative, "manifest.json"), "utf8"));
    for (const relative of [auditRelative, scannerRelative, gateRelative,
        "engine/northstarcpp/CMakeLists.txt",
        "engine/northstarcpp/modules/host/scripting.cpp",
        "engine/northstarcpp/modules/scripting/v8/v8.cpp",
        sdkRelative + "/manifest.json",
        ...manifest.modules.map(name => sdkRelative + "/" + name),
        ...["types/northstar-engine.d.ts", "input/Keys.js", "input/GamepadButtons.js",
            "scene/Entity.js", "scene/Prefab.js"].map(name => sdkRelative + "/" + name)])
        copy(relative);
    // Follow the same physical include layout as the compiled binding roots.
    // Copying a source does not prove it active: the audit reads CMake and
    // follows reachable fragments, including vehicle and appearance bindings.
    const copiedNative = new Set();
    function copyNative(relative) {
        if (copiedNative.has(relative)) return;
        copiedNative.add(relative);
        copy(relative);
        const source = fs.readFileSync(path.join(root, relative), "utf8");
        for (const match of source.matchAll(/^\s*#include\s+"([^"]+\.inc)"/gm)) {
            const included = path.posix.normalize(path.posix.join(
                path.posix.dirname(relative), match[1]));
            if (!included.startsWith("engine/northstarcpp/"))
                throw new Error("Native fixture include escaped the engine root");
            copyNative(included);
        }
    }
    for (const name of fs.readdirSync(path.join(root, hostRelative)))
        if (/^window_script.*\.(cpp|hpp)$/.test(name) ||
            ["window_app_internal.hpp", "window_vehicle_runtime.inc"].includes(name))
            copyNative(hostRelative + "/" + name);

    const bootstrap = path.join(sdkRoot, "northstar/bootstrap.js");
    fs.mkdirSync(path.dirname(bootstrap), {recursive:true});
    const compose = () => manifest.modules.map(name =>
        fs.readFileSync(path.join(sdkRoot, name), "utf8").replace(/\r\n/g, "\n")).join("");
    fs.writeFileSync(bootstrap, compose());
    expectFresh();

    // Source changes must invalidate an otherwise executable generated SDK.
    const moduleFile = path.join(sdkRoot, manifest.modules[0]);
    const updatedSource = fs.readFileSync(moduleFile, "utf8").replace(/\r\n/g, "\n") +
        "// Isolated freshness regression fixture.\n";
    fs.writeFileSync(moduleFile, updatedSource);
    expectStale();

    // Regeneration restores parity; CRLF checkouts must remain equivalent.
    fs.writeFileSync(bootstrap, compose());
    fs.writeFileSync(moduleFile, updatedSource.replace(/\n/g, "\r\n"));
    expectFresh();

    // Hand edits to the generated file are stale even if they are valid JS.
    fs.appendFileSync(bootstrap, "\n// Uncomposed generated edit.\n");
    expectStale();
} finally {
    fs.rmSync(fixture, {recursive:true, force:true});
}
console.log("PASS SDK parity freshness: source edits, regeneration, CRLF, generated edits");
