"use strict";
// Focused contract test for the project's real V8 entrypoint.
// All implementations are mocks of public @northstar/engine services.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const sourcePath = path.join(__dirname, "../../Projects/KaylaNightCity/assets/scripts/main.js");
const source = fs.readFileSync(sourcePath, "utf8");
assert.match(source, /from ["']@northstar\/engine["']/);
assert.doesNotMatch(source, /\bengine\.(?:physics|scene|ui|vehicle)\./,
    "Project must not bypass the public API");
const script = source.replace(
    /import\s*\{[\s\S]*?\}\s*from\s*["']@northstar\/engine["'];?/,
    ""
);

const keys = {Escape: 27, E: 69};
const down = new Set();
const hooks = new Map();
const emitted = [];
const calls = [];
const roots = [];
let currentScene = "menu.nscn";
const pawn = {id: "pawn-1", position: {x: 100, y: 1, z: 100}};
const npc = [
    {name: "NPC Ellie", id: "npc1", index: 21, alive: true,
        position: {x: 0, y: 1, z: 0}},
    {name: "NPC Isaac", id: "npc2", index: 22, alive: true,
        position: {x: 2, y: 1, z: 0}}
];
const actors = new Map(npc.map(x => [x.name, x]));
const objects = new Map([
    ["Mahir MT28 - Native Vehicle", {index: 7}],
    ["Mahir Supron - Native Vehicle", {index: 8}]
]);
const vehicleStates = new Map([
    [7, {speed: 5, z: 2220}],
    [8, {speed: 3, z: 2225}]
]);
const pressed = key => {
    let wasDown = false;
    return {pressed() {
        const isDown = down.has(key);
        const edge = isDown && !wasDown;
        wasDown = isDown;
        return edge;
    }, reset() { wasDown = false; }};
};

function rootFor(file) {
    const root = {
        file, mounted: false, disposed: false, text: {}, callbacks: new Map(),
        snapshot() {
            return file === "ui/main_menu.nui"
                ? [{type: "button", id: "start"}]
                : file === "ui/pause_menu.nui"
                    ? [{type: "button", id: "resume"}] : [];
        },
        setText(key, value) { this.text[key] = value; },
        set(key, value) { this.text[key] = value; },
        onPointer() {},
        onPress() {},
        onClick(id, fn) { this.callbacks.set(id, fn); },
        mount() { this.mounted = true; },
        dispose() { this.disposed = true; this.mounted = false; }
    };
    roots.push(root);
    return root;
}

const api = {
    UI: {loadAsset: file => rootFor(file),
        setTitle: title => calls.push(["title", title])},
    Events: {
        on(name, cb) { if (!hooks.has(name)) hooks.set(name, []); hooks.get(name).push(cb); },
        emit(name, data) { emitted.push([name, data]); }
    },
    Scene: {
        findByName: name => objects.get(name) ?? null,
        handleByName: name => actors.get(name) ?? null,
        findPawn: () => pawn,
        playAnimation: (...args) => calls.push(["animation", ...args]),
        get: () => null
    },
    Session: {
        scene: () => currentScene,
        pause: value => calls.push(["pause", value]),
        loadScene: file => calls.push(["loadScene", file]),
        quit: () => calls.push(["quit"])
    },
    Player: {setPaused: value => calls.push(["playerPaused", value])},
    Camera: {setMode: (...args) => calls.push(["camera", ...args])},
    Input: {isDown: key => down.has(key), createAction: key => pressed(key)},
    Keys: keys,
    Logger: {
        info: value => calls.push(["info", value]),
        warn: value => calls.push(["warn", value]),
        error: value => calls.push(["error", value])
    },
    Vehicle: {
        attach: (...args) => (calls.push(["attach", ...args]), true),
        configureRig: (...args) => (calls.push(["rig", ...args]), true),
        wheelCount: index => index === 7 ? 8 : 4,
        wheelPose: () => ({x: 0, y: 0, z: 0}),
        seatCount: () => 8,
        setDoor: (...args) => calls.push(["door", ...args]),
        waypoint: (...args) => calls.push(["waypoint", ...args]),
        state: index => vehicleStates.get(index),
        detach: index => calls.push(["detach", index])
    },
    Audio: {play: () => 1},
    Storage: {read: () => null, write: (...args) => calls.push(["save", ...args])},
    RenderProvider: {
        version: () => "1.5.0",
        setDetailLevel: value => calls.push(["detail", value])
    },
    Navigation: {
        moveTo: (...args) => calls.push(["navigate", ...args]),
        stop: (...args) => calls.push(["stopNav", ...args])
    }
};

vm.runInNewContext(script, {...api, console}, {filename: sourcePath, timeout: 2000});
function emit(name, value) {
    for (const fn of hooks.get(name) ?? []) fn(value);
}
function count(name) {
    return calls.filter(row => row[0] === name).length;
}
function tick(dt = 0.05) {
    emit("update", dt);
}
function action(name) {
    down.add(keys[name]);
    tick();
    down.clear();
    tick();
}
function click(file, id) {
    const root = roots.findLast(x => x.file === file && !x.disposed);
    assert.ok(root, "Missing active UI " + file);
    assert.ok(root.callbacks.has(id), "Missing action " + id);
    root.callbacks.get(id)();
    emit("ui.update", 0.10);
    emit("ui.update", 0.10);
}

emit("start");
assert.equal(count("attach"), 0, "Title scene must not spawn physics vehicles");
assert.ok(roots.some(x => x.file === "ui/main_menu.nui" && x.mounted));
assert.equal(count("playerPaused"), 1);

click("ui/main_menu.nui", "start");
assert.ok(calls.some(x => x[0] === "loadScene" && x[1] === "main.nscn"),
    "Start button changes to gameplay scene");
emit("stop");

currentScene = "main.nscn";
emit("start");
assert.equal(count("attach"), 2, "Only two authored vehicles are attached");
assert.equal(count("rig"), 2);
assert.equal(emitted.filter(x => x[0] === "npc.spawn").length, 2);
assert.equal(count("camera"), 1);
assert.ok(calls.some(x => x[0] === "playerPaused" && x[1] === false));
for(let i = 0; i < 90; i++) tick();
assert.ok(count("waypoint") >= 2, "Transport requests native navigation");
assert.ok(count("navigate") >= 1, "NPC requests NavMesh navigation");
assert.equal(count("attach"), 2, "Updates never duplicate native vehicle setup");

pawn.position = {x: 0.5, y: 1, z: 0};
action("E");
assert.equal(emitted.filter(x => x[0] === "npc.interact").length, 1);
tick();
assert.equal(emitted.filter(x => x[0] === "npc.interact").length, 1);

action("Escape");
assert.ok(roots.some(x => x.file === "ui/pause_menu.nui" && x.mounted));
click("ui/pause_menu.nui", "resume");
assert.ok(calls.some(x => x[0] === "pause" && x[1] === false));

emit("stop");
assert.equal(count("detach"), 2, "Scene exit releases exactly two vehicles");
assert.equal(roots.filter(x => !x.disposed && x.file === "ui/controls_hud.nui").length, 0);
console.log("PASS KaylaNightCity: title, deferred Start, world setup, transport/NPC, interaction, pause/resume and cleanup");
