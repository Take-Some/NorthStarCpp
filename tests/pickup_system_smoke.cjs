"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const api = process.argv[2] ?? path.resolve(__dirname,
    "../engine/northstarcpp/resources/sharedAssets/api");
const records = new Map();
const callbacks = new Map();
const warnings = [];
const spawns = [];
let nextIndex = 1, down = false, occluded = false;
const pawn = {index:0, id:"73", position:{x:-100, y:0, z:0}};
records.set(0, pawn);
const engine = {
    on(name, handler) {
        if (!callbacks.has(name)) callbacks.set(name, new Set());
        callbacks.get(name).add(handler);
        return () => callbacks.get(name).delete(handler);
    },
    emit(name, payload) {
        for (const handler of [...callbacks.get(name) ?? []]) handler(payload);
    },
    player:{controller:{controlledIndex:() => 0},
        motion:{eye:()=>({x:pawn.position.x,y:pawn.position.y+0.8,
            z:pawn.position.z-1})}},
    camera:{views:{angles:()=>({yaw:0,pitch:0})}},
    input:{keyboard:{isDown:() => down}, gamepads:{gamepad:() => null}},
    physics:{queries:{
        raycast:() => occluded ? {index:42, fraction:.4} : null,
        sweepSphere:() => {
            if (occluded) return {index:42, fraction:.2};
            const target = [...records.values()].find(entity =>
                entity.index > 0 && entity.position.x === pawn.position.x &&
                entity.position.z === pawn.position.z);
            return target ? {index:target.index,fraction:.3} : null;
        }
    }},
    logger:{warn:message => warnings.push(message)},
    scene:{
        entities:{
            objects(start, count) {
                return Array.from({length:count}, (_, i) => records.get(start + i));
            },
            spawn(name, x, y, z, size, mass, color, asset, layer, parent, collision) {
                assert.ok(mass > 0,"Pickup body must have positive mass");
                assert.notEqual(collision,false,"Pickup collision must be enabled");
                const index = nextIndex++;
                const entity = {index, id:String(1000 + index), name, position:{x,y,z}};
                records.set(index, entity);
                spawns.push(entity);
                return entity;
            },
            destroy(id) {
                for (const [index, entity] of records)
                    if (entity.id === id) return records.delete(index);
                return false;
            }
        },
        prefabs:{
            read(reference) {
                assert.equal(reference, "prefabs/test.nprefab");
                return {objects:[{id:"1", name:"Test prefab", parent:"0",
                    position:{x:0,y:0,z:0}, size:1, mass:1, color:0xffffff,
                    asset:"", layer:"Default", collision:true}]};
            }
        }
    }
};
const context = vm.createContext({engine});
for (const name of ["northstar/bootstrap.js", "input/Keys.js",
                    "input/GamepadButtons.js", "scene/Entity.js", "scene/Prefab.js"])
    vm.runInContext(fs.readFileSync(path.join(api, name), "utf8"), context);
const {API, Events, PickupSystem, PickupInventory, Player, UI} =
    vm.runInContext("NorthStar.modules.engine", context);

const hints = [];
UI.registerRoot(class {
    panel(){return this;}
    text(){return this;}
    setText(_id,value){hints.push(value);return this;}
    mount(){hints.push("visible");return this;}
    unmount(){hints.push("hidden");return this;}
    dispose(){hints.push("disposed");return this;}
});
assert.equal(API.pickup, PickupSystem);
const inventory = new PickupInventory({slots:1, stackLimit:2});
const pickups = new PickupSystem({inventory}).install();
const tick = (dt = .05) => engine.emit("update", dt);
const collected = [], respawned = [];
let reentered;
Events.on("pickup.collected", event => {
    collected.push(event.id);
    if (event.id === "tool") reentered = pickups.interact();
});
Events.on("pickup.respawned", event => respawned.push(event.id));

pickups.define("supply", {mode:"touch",reward:{id:"battery", count:2}, respawnSeconds:.2});
pickups.define("tool", {reward:{id:"wrench"}, mode:"interact", prefab:"prefabs/test.nprefab"});
pickups.place("crate", "supply", {x:0,y:0,z:0});
pickups.place("tool", "tool", {x:4,y:0,z:0});
assert.throws(() => pickups.place("tool", "tool", {x:4,y:0,z:0}), /Duplicate/);
assert.throws(() => pickups.define("bad", {reward:{id:"bad",count:0}}), /quantity/);
tick();
assert.equal(spawns.length, 0, "Distant placements must stay virtual");

pawn.position.x = 0;
occluded = true;
tick();
assert.equal(inventory.count("battery"), 0, "A wall must block collection");
assert.equal(records.size, 3);
occluded = false;
tick();
assert.equal(inventory.count("battery"), 2);
assert.equal(pickups.state("crate").phase, "cooldown");
assert.equal(pickups.state("crate").entityId, null);

Player.setPaused(true);
tick(.25);
assert.equal(pickups.state("crate").phase, "cooldown");
Player.setPaused(false);
tick(.25);
assert.equal(pickups.state("crate").phase, "available",
    "A full stack must keep the respawned pickup in the world");
assert.equal(inventory.count("battery"), 2);
assert.deepEqual(respawned, ["crate"]);

pawn.position.x = 4;
occluded = true;
tick();
assert.equal(pickups.focusedId,null,
    "An occluder must prevent hover and pickup");
down = true;
tick();
assert.equal(inventory.count("wrench"),0,
    "The use key must not pick up through a wall");
down = false;
tick();
occluded = false;
tick();
assert.equal(pickups.focusedId,"tool");
assert.ok(hints.includes("visible"));
assert.ok(hints.some(x=>x.includes("Pick up: tool")));
assert.equal(inventory.count("wrench"), 0);
down = true;
tick();
assert.equal(inventory.count("wrench"), 0, "A full inventory must reject the grant");
assert.equal(pickups.state("tool").phase, "available");
assert.equal(inventory.take("battery", 2), true);
tick();
assert.equal(inventory.count("wrench"), 0, "Holding the use key must not repeat");
down = false;
tick();
down = true;
tick();
assert.equal(inventory.count("wrench"), 1);
assert.equal(pickups.state("tool").phase, "collected");
assert.equal(pickups.focusedId,null);
assert.ok(hints.includes("hidden"));
assert.equal(reentered, false);
assert.deepEqual(collected, ["crate", "tool"]);

const grants = [];
let allowed = false;
const custom = new PickupSystem({interactKey:null, grant(reward, event) {
    grants.push([reward.kind, event.collectorId]);
    assert.equal(custom.interact(), false, "A pending grant cannot be collected twice");
    return allowed;
}}).install();
custom.define("credit", {mode:"interact", reward:{kind:"currency",id:"credits",count:3}});
custom.place("wallet", "credit", {x:4,y:0,z:0});
tick();
assert.equal(custom.interact(), false);
assert.equal(custom.state("wallet").phase, "available");
allowed = true;
assert.equal(custom.interact(), true);
assert.equal(custom.interact(), false);
assert.deepEqual(grants, [["currency","73"], ["currency","73"]]);

// A dynamic body can move to a new world cell before streaming out.
const moved = new PickupSystem({interactKey:null}).install();
moved.define("physical", {name:"Physical item",mode:"interact",
    reward:{id:"part"},radius:2});
moved.place("moving-item","physical",{x:4,y:0,z:0});
tick();
const movedEntity = [...records.values()].find(record =>
    record.id === moved.state("moving-item").entityId);
assert.ok(movedEntity);
movedEntity.position = {x:40,y:0,z:0};
tick();
assert.equal(moved.state("moving-item").position.x,40);
assert.equal(moved.state("moving-item").entityId,null,
    "Streaming out must not lose the physical body's position");
pawn.position.x = 40;
tick();
assert.ok(moved.state("moving-item").entityId,
    "Streaming in must respawn at the actual last position");
const movingId = moved.state("moving-item").entityId;
pawn.position.x = 65; // 25 m from the moved placement, inside the release band.
tick();
assert.equal(moved.state("moving-item").entityId, movingId);
pawn.position.x = 68;
tick();
assert.equal(moved.state("moving-item").entityId, null);
pawn.position.x = 65;
tick();
assert.equal(moved.state("moving-item").entityId, null, "Outer band must not spawn a new body");
pawn.position.x = 63;
tick();
assert.ok(moved.state("moving-item").entityId, "Re-entering the spawn radius must restore the pickup");
pawn.position.x = -100;
tick();
assert.equal(records.size, 1, "Leaving a sector must release its pickup visuals");
pawn.position.x = 0;
tick();
assert.ok(pickups.state("crate").entityId);
engine.emit("stop");
assert.equal(records.size, 1, "Stopping the scene must release remaining visuals");
assert.equal(pickups.installed, false);
assert.equal(custom.installed, false);
assert.deepEqual(warnings, []);
console.log("Pickup inventory, proximity, LOS, respawn, input, rewards and cleanup PASS");
