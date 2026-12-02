#!/usr/bin/env python3
"""Exercise cloud profile persistence through the real Player/V8 native bridge.

Uses a disposable Scene 3 fixture and --runtime-init-smoke: startup and teardown
run without a game window or render loop. No existing project is loaded or edited.
The child process is limited to 30 seconds. This validates the script/native
contract and authoring data; GPU cloud appearance has separate renderer tests.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


SCRIPT = r'''
"use strict";
let checks = 0;
function check(condition, message) {
    if (!condition) throw new Error("Cloud profile native QA: " + message);
    ++checks;
}
function rejects(operation, message) {
    let rejected = false;
    try { operation(); } catch (_) { rejected = true; }
    check(rejected, message);
}
const authored = `<?xml version="1.0"?>
<cloudProfile version="1">
  <layer band="low" enabled="true" bottomKm="1.375" topKm="3.625"
    coverage="0.41" density="1.125" windX="1.25" windZ="-0.375" lightScattering="0.875"/>
  <layer band="cirrus" enabled="false" bottomKm="7.125" topKm="8.875"
    coverage="0.2375" density="0.35" windX="2.125" windZ="0.625" lightScattering="1.375"/>
</cloudProfile>`;
engine.on("start", function () {
    const native = engine.render.sky;
    for (const name of ["configureCloudProfile", "exportCloudProfile", "clearCloudProfile", "state"])
        check(typeof native[name] === "function", "missing native method " + name);
    check(native.exportCloudProfile() === null, "fresh fixture inherited an authored profile");
    check(native.state().cloudProfileActive === false, "fresh profile state is active");
    check(native.configureCloudProfile(authored) === true, "native configure failed");
    check(native.state().cloudProfileActive === true, "native profile did not become active");
    const exported = native.exportCloudProfile();
    check(typeof exported === "string" && exported.includes('<cloudProfile version="1">'),
          "native export did not return decoded versioned XML");
    check(native.configureCloudProfile(exported) === true, "native exported XML did not reload");
    check(native.exportCloudProfile() === exported, "native XML round trip is unstable");

    const revision = native.state().revision;
    for (const invalid of [
        authored.replace('version="1">', 'version="2">'),
        authored.replace('density="1.125"', 'density="broken"'),
        authored.replace('enabled="false"', 'enabled="perhaps"'),
        authored.replace('band="cirrus"', 'band="low"'),
        '<cloudProfile version="1"><layer',
        authored + '\0<ignored>'
    ]) {
        rejects(() => native.configureCloudProfile(invalid), "native parser accepted invalid XML");
        check(native.exportCloudProfile() === exported && native.state().revision === revision,
              "invalid XML changed the last valid profile or revision");
    }
    rejects(() => native.configureCloudProfile(authored, "extra"), "native configure accepted extra arguments");
    rejects(() => native.exportCloudProfile("extra"), "native export accepted extra arguments");
    rejects(() => native.clearCloudProfile("extra"), "native clear accepted extra arguments");
    check(native.exportCloudProfile() === exported, "invalid call changed the valid profile");

    // Use the canonical embedded SDK when present; the checks above always
    // cross the real native binding, even if this build has no facade bundle.
    const modules = globalThis.NorthStar?.modules?.engine;
    let facade = "unavailable";
    if (typeof modules?.Sky === "function") {
        const Sky = modules.Sky;
        for (const name of ["configureCloudProfile", "exportCloudProfile", "clearCloudProfile"])
            check(typeof Sky[name] === "function", "embedded Sky facade is stale: " + name);
        check(Sky.exportCloudProfile() === exported, "facade cannot read the native authoring data");
        check(Sky.clearCloudProfile().cloudProfileActive === false && native.exportCloudProfile() === null,
              "facade clear did not reach native state");
        check(Sky.configureCloudProfile(exported).cloudProfileActive === true,
              "facade configure did not reach native state");
        check(native.exportCloudProfile() === exported, "facade changed XML across the native bridge");
        if (modules.API) {
            check(modules.API.sky === Sky && modules.API.render.sky === Sky,
                  "API sky aliases do not use the canonical facade");
            check(modules.API.render.sky.exportCloudProfile() === exported,
                  "nested API export differs from native state");
        }
        facade = "passed";
    }
    // Python independently parses the exported XML and verifies numeric values
    // and disabled/sparse bands, rather than trusting a self-consistent round trip.
    engine.logger.warn("CLOUD_PROFILE_RUNTIME_EXPORT " + JSON.stringify(exported));
    check(native.clearCloudProfile() === true, "native clear failed");
    check(native.exportCloudProfile() === null && native.state().cloudProfileActive === false,
          "native clear retained authoring data or active state");
    check(native.clearCloudProfile() === true && native.exportCloudProfile() === null,
          "repeated clear was not harmless");
    engine.logger.warn("CLOUD_PROFILE_RUNTIME_PASS checks=" + checks + " facade=" + facade);
});
engine.on("stop", function () {
    check(engine.render.sky.exportCloudProfile() === null, "teardown restored cleared authoring data");
    engine.logger.warn("CLOUD_PROFILE_STOP_CALLBACK_PASS");
});
// engine.on() may return a function; completion must remain JSON-serializable.
true;
'''


def make_fixture(folder: Path) -> Path:
    (folder / "northstarcpp.project.json").write_text(
        '{"name":"Cloud Profile Runtime QA"}\n', encoding="utf-8"
    )
    scripts = folder / "assets" / "scripts"
    scripts.mkdir(parents=True)
    (scripts / "main.js").write_text(SCRIPT, encoding="utf-8")
    # One locally possessed primitive Pawn keeps the existing Player startup
    # fixture contract, with no external model, texture, or game-script assets.
    payload = struct.pack("<III", 1, 1, 1).hex()
    scene = folder / "main.nscn"
    scene.write_text(
        'NorthStarCpp.Scene 3\nscene "Cloud Profile Runtime QA"\n'
        'entity 101 0 "QA Pawn" "Default" "" "" "" '
        '0 0 0 1.8 ffffff 0 75 0 0 0 1 1 1 0 1000000 1 1\n'
        f'component 101 "northstar.gameplay.pawn" 1 "{payload}"\n',
        encoding="utf-8",
    )
    return scene


def verify_export(output: str) -> None:
    marker = "CLOUD_PROFILE_RUNTIME_EXPORT "
    records = [line.partition(marker)[2].strip() for line in output.splitlines() if marker in line]
    if not records:
        raise AssertionError("Native cloud XML export marker is missing")
    xml = json.loads(records[-1])
    root = ET.fromstring(xml)
    if root.tag != "cloudProfile" or root.attrib.get("version") != "1":
        raise AssertionError("Native export has the wrong versioned root")
    layers = {layer.attrib["band"]: layer.attrib for layer in root.findall("layer")}
    if len(root.findall("layer")) != 3 or set(layers) != {"low", "cirrus", "anvil"}:
        raise AssertionError("Native export lost canonical sparse cloud bands")
    expected = {
        "low": {"bottomKm": 1.375, "topKm": 3.625, "coverage": .41, "density": 1.125,
                "windX": 1.25, "windZ": -.375, "lightScattering": .875},
        "cirrus": {"bottomKm": 7.125, "topKm": 8.875, "coverage": .2375, "density": .35,
                   "windX": 2.125, "windZ": .625, "lightScattering": 1.375},
    }
    for band, values in expected.items():
        for name, value in values.items():
            if abs(float(layers[band][name]) - value) > 1.e-12:
                raise AssertionError(f"Native XML changed {band}.{name}")
    if layers["low"]["enabled"] != "true" or any(
        layers[band]["enabled"] != "false" for band in ("cirrus", "anvil")
    ):
        raise AssertionError("Native export resurrected a disabled or unauthored cloud band")


def main() -> int:
    if len(sys.argv) != 3:
        raise SystemExit("usage: player_cloud_profile_runtime_smoke.py <player.exe> <jolt.dll>")
    player, jolt = (Path(value).resolve() for value in sys.argv[1:])
    for path in (player, jolt):
        if not path.is_file():
            raise FileNotFoundError(path)
    repository = Path(__file__).resolve().parents[1]
    temporary_root = repository / "out" / "qa"
    temporary_root.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["NORTHSTARCPP_PHYSICS_PLUGIN"] = str(jolt)
    # Use the packaged native V8 provider, not a developer sidecar override.
    for key in ("NORTHSTARCPP_SCRIPTING_PLUGIN", "NORTHSTARCPP_V8_D8_EXECUTABLE",
                "NORTHSTARCPP_V8_SIDECAR_WORKER"):
        env.pop(key, None)
    with tempfile.TemporaryDirectory(prefix="cloud-profile-", dir=temporary_root) as temporary:
        fixture = Path(temporary)
        scene = make_fixture(fixture)
        appdata = fixture / "LocalAppData"
        appdata.mkdir()
        env["LOCALAPPDATA"] = str(appdata)
        boot = subprocess.run(
            [str(player), "--runtime-init-smoke", "--fps", "--scene", str(scene)],
            cwd=player.parent, env=env, capture_output=True, text=True,
            timeout=30, errors="replace",
        )
        output = boot.stdout + "\n" + boot.stderr
        expected = (
            "Player runtime asset initialization: PASS",
            "CLOUD_PROFILE_RUNTIME_PASS",
            "CLOUD_PROFILE_STOP_CALLBACK_PASS",
        )
        missing = [marker for marker in expected if marker not in output]
        if boot.returncode or missing:
            raise AssertionError(
                f"Native cloud profile fixture failed: exit={boot.returncode} "
                f"missing={missing!r}\n{output[-8000:]}"
            )
        verify_export(output)
        for line in output.splitlines():
            if "CLOUD_PROFILE_RUNTIME_PASS checks=" in line:
                print(line.partition("CLOUD_PROFILE_RUNTIME_PASS")[2].strip())
    print("PASS native cloud profiles: real V8 configure/export/clear, stable XML and transactional validation")
    print("PASS numeric values and disabled bands; isolated startup/teardown with no game window")
    return 0


if __name__ == "__main__":
    sys.exit(main())
