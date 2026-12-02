#!/usr/bin/env python3
"""Exercise the real Player/V8/Jolt navigation bindings in an isolated scene.

The fixture contains three authored Pawns and no external meshes or user game
scripts. --runtime-init-smoke executes startup and teardown without a game
window. This checks binding/state integration, not locomotion over time or GPU
output; native NavMesh/crowd tests cover the planner and steering separately.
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
const Navigation = NorthStar.modules.engine.Navigation;
let checks = 0;
function check(condition, message) {
    if (!condition) throw new Error("NPC navigation native QA: " + message);
    ++checks;
}
function rejects(operation, message) {
    let rejected = false;
    try { operation(); } catch (_) { rejected = true; }
    check(rejected, message);
}
function roster(entity, leader, followers, formation = "column", spacing = 1.6) {
    const group = Navigation.getGroup(entity);
    check(group !== null, "missing group for " + entity);
    check(group.leader === leader, "wrong leader for " + entity);
    check(JSON.stringify(group.followers) === JSON.stringify(followers), "wrong follower order");
    check(group.formation === formation && Math.abs(group.spacing - spacing) < 0.0001,
          "formation settings did not survive native bridge");
}
engine.on("start", function () {
    check(Navigation.available(), "native navigation capability is unavailable");
    check(Navigation.getGroup("102") === null, "fresh scene inherited a group");
    check(Navigation.status("102").state === "idle", "fresh NPC should be idle");
    check(!Navigation.isMoving("102"), "fresh NPC inherited a goal");
    rejects(() => Navigation.moveTo("101", {x:2, y:0, z:0}), "player Pawn accepted an AI move");
    check(Navigation.status("101").state === "idle" && !Navigation.isMoving("101"),
          "player Pawn retained AI movement state");

    check(Navigation.setGroup("101", ["102", "103"], {formation:"pairs", spacing:2}),
          "group creation failed");
    roster("102", "101", ["102", "103"], "pairs", 2);
    check(Navigation.setGroup("101", ["102", "103"], {formation:"pairs", spacing:2}),
          "idempotent group command failed");
    const detachedSnapshot = Navigation.getGroup("103");
    detachedSnapshot.followers.push("999");
    roster("103", "101", ["102", "103"], "pairs", 2);
    rejects(() => Navigation.setGroup("102", ["103"]), "cross-group membership was accepted");
    rejects(() => engine.ai.navigation.setGroup("101", "column", 1.6, "102", "102"),
            "native duplicate-member validation was bypassed");
    rejects(() => engine.ai.navigation.setGroup("101", "column", 0, "102"),
            "native invalid-spacing validation was bypassed");
    rejects(() => engine.ai.navigation.moveTo("18446744073709551616", 0, 0, 0),
            "native uint64 overflow was accepted");
    roster("101", "101", ["102", "103"], "pairs", 2);
    check(Navigation.setGroup("102", []), "empty follower roster command failed");
    roster("101", "101", ["102", "103"], "pairs", 2);

    check(Navigation.moveTo("102", {x:6, y:0, z:4}), "individual movement failed");
    check(Navigation.getGroup("102") === null, "individual move did not detach follower");
    roster("101", "101", ["103"], "pairs", 2);
    const pending = Navigation.status("102");
    check(pending.hasGoal && pending.state === "waiting" && pending.waypointCount === 0,
          "pending path status was not reported");
    check(pending.goal.x === 6 && pending.goal.y === 0 && pending.goal.z === 4,
          "movement goal changed in native bridge");
    check(Navigation.isMoving("102"), "outstanding command was lost");
    check(Navigation.stop("102"), "stop failed");
    const stopped = Navigation.status("102");
    check(stopped.state === "idle" && !stopped.hasGoal && stopped.goal === null &&
          stopped.waypointCount === 0 && !Navigation.isMoving("102"),
          "stop retained a route or command");

    check(Navigation.setGroup("101", ["103", "102"], {formation:"wedge", spacing:3}),
          "roster replacement failed");
    check(Navigation.removeFromGroup("101"), "leader removal failed");
    roster("102", "103", ["102"], "wedge", 3);
    check(Navigation.getGroup("101") === null, "removed leader retained membership");
    check(Navigation.moveTo("103", {x:4, y:0, z:6}), "new leader could not move");
    roster("103", "103", ["102"], "wedge", 3);
    check(Navigation.stop("103"), "leader stop failed");
    roster("102", "103", ["102"], "wedge", 3);
    check(Navigation.disbandGroup("102"), "disband through follower failed");
    check(Navigation.getGroup("102") === null && Navigation.getGroup("103") === null,
          "disband left membership behind");
    check(!Navigation.disbandGroup("102") && !Navigation.removeFromGroup("102"),
          "repeated group removal was not harmless");
    check(Navigation.setGroup("101", ["102", "103"]), "group recreation failed");
    check(Navigation.setGroup("101", []), "empty leader roster did not disband");
    check(Navigation.getGroup("102") === null && Navigation.getGroup("103") === null,
          "empty roster retained followers");
    // warn is deliberately used as an always-visible diagnostic sink even
    // when the user's normal informational script logging is disabled.
    engine.logger.warn("NPC_NAVIGATION_RUNTIME_PASS checks=" + checks);
});
engine.on("stop", function () {
    // Teardown must also handle navigation commands issued by stop callbacks.
    Navigation.setGroup("101", ["102", "103"]);
    Navigation.moveTo("102", {x:2, y:0, z:2});
    engine.logger.warn("NPC_NAVIGATION_STOP_CALLBACK_PASS");
});
// ScriptRuntime evaluates a JSON-serializable completion value. engine.on()
// can return an unsubscribe function, which must not be the script result.
true;
'''


def make_fixture(folder: Path) -> Path:
    # Pin script-root discovery to this fixture even if an ancestor is a project.
    (folder / "northstarcpp.project.json").write_text(
        '{"name":"NPC Navigation Runtime QA"}\n', encoding="utf-8"
    )
    scripts = folder / "assets" / "scripts"
    scripts.mkdir(parents=True)
    (scripts / "main.js").write_text(SCRIPT, encoding="utf-8")
    lines = ["NorthStarCpp.Scene 3", 'scene "NPC Navigation Runtime QA"']
    for pawn, x, local in ((101, 0, 1), (102, 3, 0), (103, -3, 0)):
        lines.append(
            f'entity {pawn} 0 "QA Pawn {pawn}" "Default" "" "" "" '
            f'{x} 0 0 1.8 ffffff 0 75 0 0 0 1 1 1 0 1000000 1 1'
        )
        # Pawn v1 is the existing little-endian kind/auto-possess/input layout.
        payload = struct.pack("<III", 1, local, 1).hex()
        lines.append(f'component {pawn} "northstar.gameplay.pawn" 1 "{payload}"')
    scene = folder / "main.nscn"
    scene.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return scene


def main() -> int:
    if len(sys.argv) != 3:
        raise SystemExit("usage: player_npc_navigation_runtime_smoke.py <player.exe> <jolt.dll>")
    player, jolt = (Path(value).resolve() for value in sys.argv[1:])
    for path in (player, jolt):
        if not path.is_file():
            raise FileNotFoundError(path)
    repository = Path(__file__).resolve().parents[1]
    temporary_root = repository / "out" / "qa"
    temporary_root.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["NORTHSTARCPP_PHYSICS_PLUGIN"] = str(jolt)
    with tempfile.TemporaryDirectory(prefix="npc-navigation-", dir=temporary_root) as temporary:
        scene = make_fixture(Path(temporary))
        boot = subprocess.run(
            [str(player), "--runtime-init-smoke", "--fps", "--scene", str(scene)],
            cwd=player.parent, env=env, capture_output=True, text=True,
            timeout=30, errors="replace",
        )
        output = boot.stdout + "\n" + boot.stderr
        expected = (
            "Player runtime asset initialization: PASS",
            "phase=physics.provider status=PASS",
            "selected=Jolt",
            "NPC_NAVIGATION_RUNTIME_PASS",
            "NPC_NAVIGATION_STOP_CALLBACK_PASS",
        )
        missing = [marker for marker in expected if marker not in output]
        if boot.returncode or missing:
            raise AssertionError(
                f"Native NPC navigation fixture failed: exit={boot.returncode} "
                f"missing={missing!r}\n{output[-8000:]}"
            )
    print("PASS native NPC navigation: real V8 bindings, Jolt Pawns, group lifecycle and pending/stop state")
    print("PASS isolated three-Pawn startup/teardown; no user project loaded")
    return 0


if __name__ == "__main__":
    sys.exit(main())
