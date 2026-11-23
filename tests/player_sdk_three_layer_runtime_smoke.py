#!/usr/bin/env python3
"""Read-only, real Player boot+provider smoke. Not a GPU/CEF pixel QA claim.

Runs a checked-in scene with Jolt selected explicitly because Bullet 3.25
does not provide the Pawn API required by CharacterSwitchLab.
"""
from __future__ import annotations
import os
from pathlib import Path
import subprocess
import sys

def main() -> int:
    if len(sys.argv) != 4:
        raise SystemExit("usage: script.py <player.exe> <jolt.dll> <scene.nscn>")
    player, jolt, scene = (Path(arg).resolve() for arg in sys.argv[1:])
    for resource in (player, jolt, scene):
        if not resource.is_file():
            raise FileNotFoundError(resource)
    env = os.environ.copy()
    env["NORTHSTARCPP_PHYSICS_PLUGIN"] = str(jolt)
    inspection = subprocess.run(
        [str(player), "--inspect-providers"], cwd=player.parent,
        env=env, text=True, capture_output=True, timeout=20, errors="replace")
    if inspection.returncode:
        raise AssertionError("Player provider inspection failed:\n" +
                             inspection.stderr[-2500:])
    providers = [line.split("\t") for line in inspection.stdout.splitlines()[1:]]
    available = {row[0]:row for row in providers if len(row)==7 and row[6]=="OK"}
    for capability in ("engine.ecs","engine.physics","engine.scripting",
                       "engine.render","engine.ui"):
        if capability not in available:
            raise AssertionError("Player missing provider "+capability)
    if available["engine.physics"][2]!="Jolt":
        raise AssertionError("Player did not select the required Jolt provider")
    boot = subprocess.run(
        [str(player), "--runtime-init-smoke", "--fps", "--scene", str(scene)],
        cwd=player.parent, env=env, text=True, capture_output=True,
        timeout=25, errors="replace")
    message = boot.stdout + "\n" + boot.stderr
    expected = (
        "Player runtime asset initialization: PASS",
        "phase=physics.provider status=PASS",
        "selected=Jolt",
        "phase=scripts.initialize status=PASS",
        "phase=ecs.provider status=INFO",
        "state=running selected=V8",
        "phase=summary status=READY"
    )
    missing = [part for part in expected if part not in message]
    if boot.returncode or missing:
        raise AssertionError(
            "Real Player SDK bootstrap failed: exit="+str(boot.returncode) +
            " missing="+repr(missing)+"\n"+message[-4000:])
    print("PASS Player SDK native boot: Jolt + Flecs + V8 + scene",flush=True)
    print("PASS provider resolution: rendering + UI available (not GPU/CEF parity)",flush=True)
    return 0

if __name__ == "__main__":
    sys.exit(main())
