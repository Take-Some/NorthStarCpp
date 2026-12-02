#!/usr/bin/env python3
"""Exercise the embedded SDK through the real Player, V8, Flecs and Jolt.

The disposable scene owns every test entity and script. --runtime-init-smoke
runs startup and teardown without a game window or render loop. Synthetic
update events check SDK timers; collision queries cross the actual Jolt bridge.
This gate does not depend on a developer project or claim GPU/CEF pixel QA.
"""
from __future__ import annotations

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


SCRIPT = r'''
"use strict";
const modules = NorthStar.modules.engine;
const {API, Engine, Script, Factory, Capabilities, Time, VFX} = modules;
let checks = 0, starts = 0, stops = 0, updates = 0, events = 0;
let periodic = 0, once = 0, released = 0, failedReleased = 0;
let owned = null;
function check(condition, message) {
    if (!condition) throw new Error("SDK native QA: " + message);
    ++checks;
}
function rejects(operation, message, code = null) {
    let error = null;
    try { operation(); } catch (caught) { error = caught; }
    check(error !== null && (code === null || error.code === code), message);
}
class Probe extends Script {
    start() {
        ++starts;
        this.listen("sdk.fixture.event", value => { events += value; });
        this.every(0.25, () => { ++periodic; });
        this.after(0.5, () => { ++once; });
        owned = this.own(API.Factory.entity({
            name:"SDK Runtime Box", position:{x:4,y:1,z:0},
            size:1, mass:0, collision:true
        }));
        const release = () => { ++released; };
        this.own(release);
        this.own(release);
    }
    update() { ++updates; }
    stop() { ++stops; }
}
class FailingProbe extends Script {
    start() {
        this.own(() => { ++failedReleased; });
        this.listen("sdk.fixture.failure", () => {
            throw new Error("Intentional SDK error-isolation fixture");
        });
    }
}
const probe = Factory.script(Probe);
const failing = Factory.script(FailingProbe);
engine.on("start", function () {
    check(API === Engine && API.Factory === Factory, "canonical API identities differ");
    check(starts === 1 && probe.installed && failing.installed, "native start did not install scripts");
    check(owned !== null && owned.alive, "native entity creation failed");
    const pawn = Factory.existing("SDK QA Pawn");
    check(pawn.id === "101" && pawn.alive, "authored entity lookup lost identity");
    check(Factory.existing("SDK Missing Pawn", false) === null, "optional lookup fabricated an entity");
    rejects(() => Factory.existing("SDK Missing Pawn"), "required lookup accepted a missing actor");
    check(API.ecs.available("get") && !API.ecs.available("missing") &&
          !API.ecs.available("constructor"), "ECS discovery trusted a proxy placeholder");
    check(API.ecs.has(pawn, "Name") && API.ecs.query("Name").includes(pawn.id),
          "real Flecs query lost the authored Pawn's stable ID");

    check(Capabilities.has("physics.raycast") && Capabilities.has("physics.sweepSphere"),
          "real native query capabilities are unavailable");
    check(!Capabilities.has("constructor") && !Capabilities.has("sdk.unknown"),
          "unknown capability was accepted");
    check(Object.isFrozen(Capabilities.list()), "capability snapshot is mutable");
    const from = {x:4,y:5,z:0}, to = {x:4,y:-1,z:0};
    const ray = API.physics.raycast(from, to, pawn.index);
    check(ray !== null && ray.index === owned.index && ray.fraction > 0 && ray.fraction < 1,
          "real Jolt raycast did not hit the owned primitive");
    const sweep = API.physics.sweepSphere(from, to, 0.1, pawn.index);
    check(sweep !== null && sweep.index === owned.index && sweep.fraction > 0 && sweep.fraction < 1,
          "real Jolt sphere sweep did not hit the owned primitive");

    // These extension routes have no implementation in the bundled host.
    // The V8 namespace proxy still produces callable placeholders for them.
    for (const name of ["physics.sweepSphereChannel", "particles.emit", "assets.open", "audio.pauseVoice"])
        check(!Capabilities.has(name), "unbound native extension reported available: " + name);
    rejects(() => API.physics.sweepSphereChannel(from, to, 0.1, "Pawn", pawn.index),
            "unbound collision-channel sweep was dispatched", "CAPABILITY_UNAVAILABLE");
    check(!API.assets.available("mesh"), "generic asset availability trusted a proxy placeholder");
    rejects(() => API.assets.open("models/qa.ydd", "mesh"),
            "unbound asset loader was dispatched", "CAPABILITY_UNAVAILABLE");
    check(!API.particles.available("sdk.optional") &&
          !API.particles.tryEmit("sdk.optional", {position:from}),
          "unbound particle provider reported success");
    rejects(() => API.particles.emit("sdk.optional", {position:from}),
            "unbound particle emission was dispatched");
    check(typeof API.audio.supportsVoices() === "boolean", "audio capability probe did not return a boolean");

    for (const name of ["PrefabInstance", "VFXDecals", "VFXExplosions", "VFXFire", "VFXParticles", "VFXWeather"])
        check(!Object.hasOwn(modules, name), "type-only helper became a duplicate runtime export: " + name);
    check(typeof VFX.explosions.emit === "function" && typeof VFX.weather.state === "function",
          "nested VFX service paths are unavailable");

    const recipe = value => value;
    const previous = Factory.register("project.sdk_fixture", recipe);
    check(previous.dispose() === true, "initial recipe release failed");
    const current = Factory.register("project.sdk_fixture", recipe);
    check(previous.dispose() === false, "old recipe disposer remained active");
    check(Factory.create("project.sdk_fixture", 42) === 42,
          "old recipe disposer removed its replacement");
    current.dispose();
    rejects(() => Factory.create("project.sdk_fixture", 42), "released recipe remains registered");

    API.events.emit("sdk.fixture.event", 3);
    check(events === 3, "script-owned event did not run through native V8 dispatch");
    API.events.emit("sdk.fixture.failure");
    check(!failing.installed && failedReleased === 1 && probe.installed,
          "one failing script leaked or stopped another script");
    API.events.emit("update", 1.25);
    check(periodic === 5 && once === 1 && updates === 1 && probe.installed,
          "long simulation delta broke timers or script lifetime");
    API.events.emit("update", 2.5);
    check(periodic === 13 && once === 1 && updates === 2 && Time.delta === 2.5,
          "timer catch-up exceeded its bound or detached the shared clock");
    engine.logger.warn("SDK_NATIVE_RUNTIME_PASS checks=" + checks);
});
engine.on("stop", function () {
    check(stops === 1 && !probe.installed && probe.context === null,
          "native stop did not retire the script");
    check(released === 1 && failedReleased === 1, "owned resource release was lost or repeated");
    check(owned !== null && !owned.alive, "script-owned native entity survived teardown");
    check(Time.delta === 0, "native stop left the simulation clock attached");
    API.events.emit("sdk.fixture.event", 20);
    API.events.emit("update", 0.5);
    check(events === 3 && periodic === 13 && updates === 2,
          "disposed subscriptions or timers ran after native stop");
    engine.logger.warn("SDK_NATIVE_STOP_PASS checks=" + checks);
});
// ScriptRuntime requires a JSON-serializable completion value.
true;
'''


def make_fixture(folder: Path) -> Path:
    (folder / "northstarcpp.project.json").write_text(
        '{"name":"SDK Native Contract QA"}\n', encoding="utf-8"
    )
    scripts = folder / "assets" / "scripts"
    scripts.mkdir(parents=True)
    (scripts / "main.js").write_text(SCRIPT, encoding="utf-8")
    payload = struct.pack("<III", 1, 1, 1).hex()
    scene = folder / "main.nscn"
    scene.write_text(
        'NorthStarCpp.Scene 3\nscene "SDK Native Contract QA"\n'
        'entity 101 0 "SDK QA Pawn" "Default" "" "" "" '
        '0 0 0 1.8 ffffff 0 75 0 0 0 1 1 1 0 1000000 1 1\n'
        f'component 101 "northstar.gameplay.pawn" 1 "{payload}"\n',
        encoding="utf-8",
    )
    return scene


def main() -> int:
    if len(sys.argv) != 3:
        raise SystemExit("usage: player_sdk_three_layer_runtime_smoke.py <player.exe> <jolt.dll>")
    player, jolt = (Path(value).resolve() for value in sys.argv[1:])
    for resource in (player, jolt):
        if not resource.is_file():
            raise FileNotFoundError(resource)
    temporary_root = Path(__file__).resolve().parents[1] / "out" / "qa"
    temporary_root.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["NORTHSTARCPP_PHYSICS_PLUGIN"] = str(jolt)
    # Exercise the bundled V8 provider and isolate user runtime configuration.
    for key in ("NORTHSTARCPP_SCRIPTING_PLUGIN", "NORTHSTARCPP_V8_D8_EXECUTABLE",
                "NORTHSTARCPP_V8_SIDECAR_WORKER"):
        env.pop(key, None)
    with tempfile.TemporaryDirectory(prefix="sdk-native-", dir=temporary_root) as temporary:
        fixture = Path(temporary)
        scene = make_fixture(fixture)
        appdata = fixture / "LocalAppData"
        appdata.mkdir()
        env["LOCALAPPDATA"] = str(appdata)
        inspection = subprocess.run(
            [str(player), "--inspect-providers"], cwd=player.parent,
            env=env, text=True, capture_output=True, timeout=15, errors="replace"
        )
        if inspection.returncode:
            raise AssertionError("Player provider inspection failed:\n" + inspection.stderr[-2500:])
        providers = [line.split("\t") for line in inspection.stdout.splitlines()[1:]]
        available = {row[0]: row for row in providers if len(row) == 7 and row[6] == "OK"}
        for capability in ("engine.ecs", "engine.physics", "engine.scripting", "engine.render", "engine.ui"):
            if capability not in available:
                raise AssertionError("Player missing provider " + capability)
        if available["engine.physics"][2] != "Jolt":
            raise AssertionError("Player did not select the required Jolt provider")
        boot = subprocess.run(
            [str(player), "--runtime-init-smoke", "--fps", "--scene", str(scene)],
            cwd=player.parent, env=env, text=True, capture_output=True,
            timeout=25, errors="replace"
        )
        output = boot.stdout + "\n" + boot.stderr
        expected = (
            "Player runtime asset initialization: PASS",
            "phase=physics.provider status=PASS", "selected=Jolt",
            "phase=scripts.initialize status=PASS", "state=running selected=V8",
            "SDK_NATIVE_RUNTIME_PASS", "SDK_NATIVE_STOP_PASS",
            "phase=summary status=READY",
        )
        missing = [part for part in expected if part not in output]
        if boot.returncode or missing:
            raise AssertionError(
                f"Real Player SDK fixture failed: exit={boot.returncode} "
                f"missing={missing!r}\n{output[-10000:]}"
            )
        for marker in ("SDK_NATIVE_RUNTIME_PASS", "SDK_NATIVE_STOP_PASS"):
            for line in output.splitlines():
                if marker in line:
                    print(marker + " " + line.partition(marker)[2].strip())
    print("PASS real Player SDK: native entities, Jolt queries, capability failures and V8 script ownership")
    print("PASS isolated startup/teardown and bounded synthetic SDK ticks; no render-loop claim")
    return 0


if __name__ == "__main__":
    sys.exit(main())
