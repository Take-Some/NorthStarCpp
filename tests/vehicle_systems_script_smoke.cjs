"use strict";

// Focused contract test for the authored VehicleSystemsTest script.
// This is a public-SDK harness, not a substitute for native Jolt/Player QA.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const sourcePath = path.resolve(
    __dirname, "../../Projects/VehicleSystemsTest/assets/scripts/main.js"
);
const source = fs.readFileSync(sourcePath, "utf8");
assert.match(source, /from ["']@northstar\/engine["']/);

const script = source.replace(
    /import\s*\{[\s\S]*?\}\s*from\s*["']@northstar\/engine["'];?/,
    ""
);

const Keys = Object.fromEntries([
    "Digit0", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5",
    "Digit6", "Digit7", "Digit8", "Digit9", "E", "F", "G", "R",
    "W", "A", "S", "D", "I", "J", "K", "L", "Space"
].map((key, index) => [key, index + 1]));

const sceneNames = [
    "QA MT28 BUS", "QA FOLLOWER CAR", "PLAYER SCOUT 01",
    "QA Driver", "QA Passenger A", "QA Passenger B"
];
const entities = sceneNames.map((name, index) => ({name, index: index + 10}));
const bus = entities[0].index;
const car = entities[1].index;
const scout = entities[2].index;

const calls = [];
const held = new Set();
const createdActions = new Map();
const hudText = {};
const hud = {
    mounted: false,
    disposed: false,
    batch(fn) { fn(); },
    setText(name, value) { hudText[name] = value; },
    mount() { this.mounted = true; },
    dispose() { this.disposed = true; this.mounted = false; }
};

let playerEye = {x: 0, y: 1.7, z: 0};
const player = {
    paused: false,
    entityId: "pawn-1",
    eye: () => ({...playerEye})
};

const positions = new Map([
    [bus, {x: 2, y: 0, z: 20, speed: 5}],
    [car, {x: 0, y: 0, z: 30, speed: 6}],
    [scout, {x: 2, y: 0, z: 2, speed: 0}]
]);

const Vehicle = {
    available: () => true,
    attach: (...args) => calls.push(["attach", ...args]),
    configureRig: (...args) => calls.push(["configureRig", ...args]),
    loadRoadGraph: (...args) => calls.push(["loadRoadGraph", ...args]),
    state: index => positions.get(index),
    damageState: () => ({body: 0.12, impacts: 1}),
    signalState: () => "green",
    routeTo: (...args) => calls.push(["routeTo", ...args]),
    setSignal: (...args) => calls.push(["setSignal", ...args]),
    occupy: (...args) => calls.push(["occupy", ...args]),
    exitSeat: (...args) => calls.push(["exitSeat", ...args]),
    drive: (...args) => calls.push(["drive", ...args]),
    applyImpact: (...args) => {
        calls.push(["applyImpact", ...args]);
        return {ok: true};
    },
    repair: (...args) => calls.push(["repair", ...args]),
    enterDriver: (...args) => calls.push(["enterDriver", ...args]),
    exitDriver: (...args) => calls.push(["exitDriver", ...args]),
    detach: (...args) => calls.push(["detach", ...args])
};

const citizens = [];
const Prefab = {
    instantiate(asset, options) {
        assert.ok(new Set([
            "prefabs/characters/female_corporate_01.nprefab",
            "prefabs/characters/female_casual_02.nprefab",
            "prefabs/characters/female_streetworn_01.nprefab",
            "prefabs/characters/female_punk_01.nprefab",
        ]).has(asset), "Only source-backed native appearance variants");
        assert.equal(options.physics, "visual");
        const root = {
            index: 1000 + citizens.length, position: {...options.position},
            rotation: null, alive: true,
            setPosition(value) {this.position = {...value}; return this;},
            setRotation(value) {this.rotation = {...value}; return this;}
        };
        const spawned = {
            root,
            get alive() {return root.alive;},
            destroy() {
                assert.ok(root.alive, "Citizen destroyed only once");
                root.alive = false;
                calls.push(["citizenDestroyed", root.index]);
                return 1;
            }
        };
        citizens.push(spawned);
        calls.push(["citizenSpawned", asset]);
        return spawned;
    }
};

let instance = null;
const context = {
    Factory: {script(Type) { instance = new Type(); return instance; }},
    Script: class {},
    Scene: {iterate: () => entities,
        playAnimation: (index, clip) => {calls.push(["npcAnimation",index,clip]); return true;}},
    Prefab,
    Character: {appearance: {
        equip(index,slot,model) {
            assert.ok(Number.isInteger(index) && index>=1000);
            assert.ok(["Head","Hair","UpperBody","LowerBody","Footwear","Accessories"].includes(slot));
            assert.match(model,/^characters\/.*\.ydd$/);
            calls.push(["wardrobeEquip",index,slot,model]);
            return "characters/_appearance/mock_"+index+"_"+slot+".ydd";
        }
    }},
    Player: player,
    Vehicle,
    Input: {
        isDown: key => held.has(key),
        createAction(key) {
            assert.equal(createdActions.has(key), false,
                "Each action should be created only once");
            let wasDown = false;
            const action = {
                pressed() {
                    const down = held.has(key);
                    const result = down && !wasDown;
                    wasDown = down;
                    return result;
                },
                reset() { wasDown = false; }
            };
            createdActions.set(key, action);
            return action;
        }
    },
    Keys,
    UI: {
        loadAsset(name, options) {
            assert.equal(name, "ui/vehicle_lab_hud.nui");
            assert.equal(options.layer, "mission");
            return hud;
        }
    },
    Logger: {info(message) { calls.push(["info", message]); },
             warn(message) { calls.push(["warn", message]); }},
    RenderSky: {configure(options) {
        assert.equal(options.enabled, true);
        calls.push(["sky", options.timeOfDay]);
    }},
    Session: {restart() { calls.push(["restart"]); }},
    Map, Set, Number, Math, Error, JSON, Object, String
};

vm.runInNewContext(script, context, {filename: sourcePath, timeout: 1500});
assert.ok(instance, "Factory.script must install VehicleLab");
instance.start();

function count(operation) {
    return calls.filter(call => call[0] === operation).length;
}
function matching(operation, predicate = () => true) {
    return calls.filter(call => call[0] === operation && predicate(call));
}
function tick(keys = [], dt = 0.016) {
    held.clear();
    for (const key of keys) held.add(Keys[key]);
    instance.update(dt);
}
function tap(key) {
    tick([key]);
    tick();
}

assert.equal(citizens.length, 12, "12 modular, native-skinned citizens are instantiated");
assert.equal(new Set(calls.filter(call => call[0] === "citizenSpawned")
    .map(call => call[1])).size, 4,
    "All four original source-backed skinned appearance families are used");
assert.equal(count("npcAnimation"), 9, "All nine walkers receive original walk YCD once");
const wardrobeEdits=matching("wardrobeEquip");
assert.ok(wardrobeEdits.length>=20,"Multiple independent native outfit slots applied");
assert.equal(wardrobeEdits.filter(v=>v[2]==="Accessories").length,12,
    "Every citizen gets its own original source accessory set");
assert.equal(new Set(wardrobeEdits.filter(v=>v[2]==="Accessories")
    .map(v=>v[3])).size,8,"Eight distinct real accessory geometries are distributed");
const previousPedestrianZ = citizens[1].root.position.z;
tick([], 0.05);
assert.ok(citizens[1].root.position.z > previousPedestrianZ,
    "Pedestrians advance smoothly along off-road shoulder waypoints");
assert.ok(citizens[1].root.rotation !== null, "Pedestrian has native heading");
assert.equal(count("npcAnimation"), 9,
    "Walk clip must not restart on every update");
assert.equal(count("attach"), 3, "One native vehicle per authored entity");
assert.equal(count("configureRig"), 3);
assert.equal(count("loadRoadGraph"), 1);
assert.equal(hud.mounted, true);
assert.match(hudText.progress, /RIDERS 0/);

tick(["Digit1"]);
tick(["Digit1"]);
tick(["Digit1"]);
assert.equal(matching("routeTo", call => call[1] === bus).length, 1,
    "Holding 1 must issue only one route");
tick();
tap("Digit2");
assert.equal(matching("routeTo", call => call[1] === car).length, 1);

tap("Digit3");
tap("Digit4");
assert.deepEqual(matching("setSignal").map(x => [x[1], x[2]]),
    [[1, "red"], [2, "green"], [1, "green"], [2, "red"]]);

tap("Digit5");
assert.equal(count("occupy"), 3);
tap("Digit6");
assert.equal(count("exitSeat"), 3);

tap("Digit7");
assert.ok(matching("drive", call => call[1] === bus && call[2].brake === 1).length);
tap("Digit8");
assert.equal(matching("applyImpact", x => x[1] === bus && x[2] === 60000).length, 1);
tap("Digit9");
assert.equal(count("repair"), 1);

tap("Digit0");
tick(["I", "L"]);
assert.ok(matching("drive", call => call[1] === bus &&
    call[2].throttle === 1 && call[2].steer === 1).length,
    "Manual bus controls use native Vehicle.drive");

tap("E");
assert.equal(count("enterDriver"), 1);
tick(["W", "D"]);
assert.ok(matching("drive", call => call[1] === scout &&
    call[2].throttle === 1 && call[2].steer === 1).length,
    "Scout uses native vehicle controls");
tick(["S"]);
assert.ok(matching("drive", call => call[1] === scout &&
    call[2].throttle === -0.6).length, "Reverse gear remains available");
tick(["Space"]);
assert.ok(matching("drive", call => call[1] === scout &&
    call[2].brake === 1 && call[2].throttle === 0).length);

tap("F");
assert.equal(count("exitDriver"), 1);
playerEye = {x: 17, y: 1.7, z: 6};
tap("G");
assert.ok(calls.some(entry => entry[0] === "info" &&
    String(entry[1]).includes("Mara: Take Scout 01")),
    "Dispatcher dialogue initiates a native-vehicle delivery mission");
const scoutState = positions.get(scout);
scoutState.x = 3;
scoutState.z = 305;
scoutState.speed = 0;
tick();
assert.ok(calls.some(entry => entry[0] === "info" &&
    String(entry[1]).includes("Delivery completed")),
    "Mission completion requires a stopped native scout within the depot");
tap("R");
assert.equal(count("restart"), 1);

player.paused = true;
const beforePause = count("drive");
tick(["I", "L"]);
assert.equal(count("drive"), beforePause, "Paused project never drives vehicles");
player.paused = false;
tick();

instance.stop();
assert.equal(count("detach"), 3);
assert.equal(hud.disposed, true);
assert.equal(count("citizenDestroyed"), 12,
    "Every runtime NPC must be destroyed on project shutdown");
instance.onDestroy();
assert.equal(count("detach"), 3, "Destroy after stop must be idempotent");

console.log("PASS VehicleSystemsTest: setup, one-shot keys, routes, signals, passengers, damage, scout/bus input, HUD and cleanup");
