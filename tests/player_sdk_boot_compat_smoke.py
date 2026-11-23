#!/usr/bin/env python3
"""Release regression: a rebuilt Player must load every authored playerConfig.

Confirms the embedded protected SDK and actual project JavaScript are compatible.
The no-window runtime smoke constructs the real Player/V8/Jolt/ECS application.
"""
from __future__ import annotations
import argparse
from pathlib import Path
import subprocess
import sys

PROJECTS=(
    "CharacterSwitchLab",
    "AbbyPistolDemo",
    "NorthStarWeaponRange",
    "KaylaNightCity",
)

def main()->int:
    parser=argparse.ArgumentParser()
    parser.add_argument("--player",required=True,type=Path)
    parser.add_argument("--root",required=True,type=Path)
    args=parser.parse_args()
    exe=args.player.resolve()
    root=args.root.resolve()
    if not exe.is_file():
        raise FileNotFoundError(exe)
    passed=0
    for project in PROJECTS:
        scene=root.parent/"Projects"/project/"main.nscn"
        if not scene.is_file():
            if project=="NorthStarWeaponRange":
                print(f"SKIP {project}: optional project scene absent")
                continue
            raise FileNotFoundError(scene)
        process=subprocess.run(
            [str(exe),"--runtime-init-smoke","--fps",
             "--scene",str(scene)],
            cwd=root,capture_output=True,text=True,
            errors="replace",timeout=35)
        output=process.stdout+"\n"+process.stderr
        required=("Player runtime asset initialization: PASS",
                  "phase=scripts.initialize status=PASS",
                  "phase=summary status=READY")
        failed=[token for token in required if token not in output]
        if process.returncode or failed or "weaponAnimations is not a function" in output:
            print(f"FAIL {project} exit={process.returncode} missing={failed}",
                  file=sys.stderr)
            print(output[-8000:],file=sys.stderr)
            return 1
        passed+=1
        print(f"PASS {project}: embedded SDK + project scripts + runtime")
    if passed<3:
        raise RuntimeError("Too few available project scenes for SDK compatibility QA")
    print(f"PASS Player SDK ABI: {passed}/{passed} available project scenes start without TypeError")
    return 0

if __name__=="__main__":
    try:sys.exit(main())
    except (OSError,subprocess.TimeoutExpired) as error:
        print(f"FAIL Player SDK compatibility: {error}",file=sys.stderr)
        sys.exit(2)
