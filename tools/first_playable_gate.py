#!/usr/bin/env python3
"""NorthStar First Playable: conservative, reproducible runtime QA gate.

This orchestrator never edits project assets, engine source or dist. A green
component test is not evidence of a complete continuous playable session.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
TARGETS = {
    "core": (
        "northstarcpp_jolt_physics",
        "northstarcpp_player_blueprint_physics",
        "northstarcpp_animation_graph",
        "northstarcpp_navigation_navmesh",
        "northstarcpp_vehicle_cabin",
        "northstarcpp_save_game",
    ),
    "integration": (
        "northstarcpp_navigation_crowd",
        "northstarcpp_pistol_ads_gpu_continuous",
        "northstarcpp_player_sdk_boot_compatibility",
    ),
    "gpu": (
        "northstarcpp_sky_gpu_uniform_d3d12_hardware",
        "northstarcpp_sky_gpu_uniform_vulkan_hardware",
        "northstarcpp_renderer_parity_fixture_hardware",
    ),
}
PROJECTS = (
    "NorthStarFirstPersonPlatform",
    "KaylaNightCity",
    "VehicleSystemsTest",
    "AbbyPistolDemo",
)
REQUIRED_SCENARIO = (
    "project_load", "pawn_spawn", "jolt_movement_and_collision",
    "animation", "ads_and_firing", "vehicle_enter_exit",
    "multiple_npcs", "weather_change", "save_restore_after_restart",
    "same_scene_d3d12_vulkan",
)

def now() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="seconds")

def digest(path: Path) -> str | None:
    if not path.is_file():
        return None
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()

def git_status() -> dict:
    try:
        rev = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT,
                             capture_output=True, text=True, timeout=10)
        dirty = subprocess.run(["git", "status", "--porcelain"], cwd=ROOT,
                               capture_output=True, text=True, timeout=15)
        return {"revision": rev.stdout.strip() if rev.returncode == 0 else None,
                "dirty": bool(dirty.stdout.strip()) if dirty.returncode == 0 else None,
                "dirty_entries": len(dirty.stdout.splitlines()) if dirty.returncode == 0 else None}
    except (OSError, subprocess.TimeoutExpired):
        return {"revision": None, "dirty": None, "dirty_entries": None}

def command(cmd: list[str], cwd: Path, env: dict, output: Path,
            timeout: int) -> dict:
    began = time.perf_counter()
    code, timed_out, failure = None, False, ""
    with output.open("wb") as log:
        try:
            process = subprocess.Popen(cmd, cwd=cwd, env=env,
                                       stdout=log, stderr=subprocess.STDOUT)
            try:
                code = process.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                timed_out = True
                process.kill()
                code = process.wait(timeout=15)
        except (OSError, subprocess.TimeoutExpired) as exc:
            failure = str(exc)
    lines = output.read_text(encoding="utf-8", errors="replace")
    return {"command": cmd, "exit_code": code, "timed_out": timed_out,
            "duration_s": round(time.perf_counter() - began, 3),
            "error": failure, "tail": lines[-2200:]}

def case(name: str, status: str, *, reason: str = "", evidence: dict | None = None) -> dict:
    return {"id": name, "status": status, "reason": reason, "evidence": evidence or {}}

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", action="store_true",
                        help="Execute selected existing tests and runtime initialization")
    parser.add_argument("--profile", choices=("quick", "integration", "full"),
                        default="quick")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "out/build")
    parser.add_argument("--player", type=Path)
    parser.add_argument("--report-dir", type=Path, default=ROOT / "out/qa/first_playable")
    parser.add_argument("--timeout", type=int, default=90)
    args = parser.parse_args()
    if args.timeout < 5:
        parser.error("--timeout must be >= 5")
    build = args.build_dir.resolve()
    player = (args.player or build / "northstarcpp_player.exe").resolve()
    out = args.report_dir.resolve() / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    out.mkdir(parents=True, exist_ok=False)
    logs = out / "logs"
    logs.mkdir()
    env = os.environ.copy()
    ctest = shutil.which("ctest")
    report = {
        "schema": 1,
        "kind": "northstar_first_playable_gate",
        "started_at": now(),
        "mode": "execute" if args.run else "plan",
        "profile": args.profile,
        "root": str(ROOT),
        "build_dir": str(build),
        "player": str(player),
        "player_sha256": digest(player),
        "source": git_status(),
        "machine": {"os": platform.platform(), "python": platform.python_version()},
        "component_cases": [],
        "scenario": {},
        "limitations": [
            "Component and GPU fixture tests do not prove one uninterrupted playable session.",
            "The renderer fixture does not establish D3D12/Vulkan parity in the authored game scene.",
            "Tests against an existing build do not establish that it was rebuilt from the working tree.",
            "Manual controls, animation visual fidelity, save/restart and game export need independent acceptance.",
        ],
    }
    cases = report["component_cases"]
    def record(name: str, result: dict, scope: str) -> None:
        status = "passed" if result["exit_code"] == 0 and not result["timed_out"] else "failed"
        if status == "passed" and re.search(r"\*\*\*Skipped|100% tests passed, 0 tests", result["tail"]):
            status = "blocked"
        cases.append(case(name, status, reason=scope, evidence=result))
        print(f"{status.upper():7} {name}", flush=True)

    required_files = {
        name: ROOT.parent / "Projects" / name / "main.nscn" for name in PROJECTS
    }
    for name, scene in required_files.items():
        found = scene.is_file()
        cases.append(case("project:" + name, "passed" if found else "blocked",
                          reason="Authored startup scene present" if found
                          else "Missing project scene: do not fabricate or replace user work",
                          evidence={"path": str(scene)}))
        print(("PASS   " if found else "BLOCKED") + " project:" + name, flush=True)

    selected = list(TARGETS["core"])
    if args.profile in ("integration", "full"):
        selected += TARGETS["integration"]
    if args.profile == "full":
        selected += TARGETS["gpu"]

    known = set()
    if ctest and build.exists():
        try:
            listed = subprocess.run([ctest, "--test-dir", str(build), "-N"],
                                    cwd=ROOT, capture_output=True, text=True,
                                    errors="replace", timeout=35)
            if listed.returncode == 0:
                known = set(re.findall(r"Test\s+#\d+:\s+(\S+)", listed.stdout))
        except (OSError, subprocess.TimeoutExpired):
            pass
    for test in selected:
        if test not in known:
            cases.append(case("ctest:" + test, "blocked",
                              reason="Test not registered in selected CMake build"))
            print("BLOCKED ctest:" + test, flush=True)
            continue
        if args.run:
            result = command([ctest, "--test-dir", str(build), "-R",
                              "^" + re.escape(test) + "$", "--output-on-failure"],
                             ROOT, env, logs / (test + ".log"), args.timeout)
            record("ctest:" + test, result, "Isolated native regression")
        else:
            cases.append(case("ctest:" + test, "not_run",
                              reason="Registered; use --run for execution"))

    # Both providers use the SAME authored scene in each bootstrap probe.
    # Init smoke establishes startup only, not GPU image parity or gameplay.
    for project in ("KaylaNightCity", "VehicleSystemsTest", "AbbyPistolDemo"):
        scene = required_files[project]
        if not scene.is_file() or not player.is_file():
            cases.append(case("bootstrap:" + project, "blocked",
                              reason="Player executable or scene unavailable"))
            continue
        if not args.run:
            cases.append(case("bootstrap:" + project, "not_run"))
            continue
        for provider in (("d3d12", "vulkan") if args.profile == "full" else ("d3d12",)):
            run_env = env.copy()
            run_env["NORTHSTARCPP_RENDER_PROVIDER"] = provider
            run_env["NORTHSTARCPP_PHYSICS_PROVIDER"] = "jolt"
            cmd = [str(player), "--runtime-init-smoke", "--fps", "--scene",
                   str(scene), "--shared-assets",
                   str(ROOT / "engine/northstarcpp/resources/sharedAssets")]
            name = "bootstrap:" + project + ":" + provider
            result = command(cmd, player.parent, run_env,
                             logs / (name.replace(":", "-") + ".log"), args.timeout)
            if result["exit_code"] == 0 and not result["timed_out"]:
                text = (logs / (name.replace(":", "-") + ".log")).read_text(
                    encoding="utf-8", errors="replace")
                required = ("phase=scripts.initialize status=PASS",
                            "phase=summary status=READY",
                            "Player runtime asset initialization: PASS")
                script_exception = re.search(
                    r"\[project\.script\].*\[warn\].*(?:Error:|Exception:)",
                    text, re.IGNORECASE,
                )
                if not all(token in text for token in required):
                    result["error"] = "Missing required runtime boot markers"
                    result["exit_code"] = 1
                elif script_exception:
                    result["error"] = "Project script threw during bootstrap: " + script_exception.group(0)[-600:]
                    result["exit_code"] = 1
            record(name, result, "Real Player/V8/Jolt bootstrap; no gameplay traversal")

    # A longer real-world NPC/vehicle scene check exists, but does not cover
    # save/restart, weapon firing or full interactive traversal.
    extended = ROOT / "tests/nightcity_gameplay_live_acceptance.py"
    if args.profile == "full" and args.run and extended.is_file() and player.is_file():
        result = command([sys.executable, str(extended), str(player)], ROOT, env,
                         logs / "nightcity-live.log", max(120, args.timeout))
        record("nightcity:live_npc_and_vehicle", result,
               "Longer real Player scene check, not full First Playable")
    elif args.profile == "full":
        cases.append(case("nightcity:live_npc_and_vehicle", "blocked",
                          reason="Executable, test or --run unavailable"))

    # Strict: no scenario requirement receives a PASS from a smoke or bootstrap.
    for item in REQUIRED_SCENARIO:
        report["scenario"][item] = {
            "status": "pending",
            "evidence": None,
            "reason": "Single uninterrupted session not yet instrumented and accepted",
        }
    blockers = [x["id"] for x in cases if x["status"] in ("blocked", "failed")]
    report["blockers"] = blockers
    report["first_playable_accepted"] = False
    report["status"] = ("failed" if any(x["status"] == "failed" for x in cases)
                        else "blocked" if blockers else "partial")
    report["finished_at"] = now()
    report["summary"] = {
        s: sum(x["status"] == s for x in cases)
        for s in ("passed", "failed", "blocked", "not_run")
    }
    target = out / "summary.json"
    temp = out / "summary.json.tmp"
    temp.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    os.replace(temp, target)
    print(f"\nFirst Playable accepted: NO | status={report['status']}", flush=True)
    print("Report: " + str(target), flush=True)
    # 3 = acceptance incomplete, 1 = a measured failure, 2 = plan-only.
    return 1 if report["status"] == "failed" else 2 if not args.run else 3

if __name__ == "__main__":
    raise SystemExit(main())
