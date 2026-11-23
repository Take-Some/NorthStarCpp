"""Isolated native frame-time QA for KaylaNightCity's authored NEF8 prologue.
Does not modify project scripts, gameplay or engine distributions.
"""
from __future__ import annotations
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
SCENE=ROOT.parent/"Projects/KaylaNightCity/main.nscn"
PLAYER=ROOT/"out/build/northstarcpp_player.exe"
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
OUTPUT=ROOT/"out/qa/timecycle_nightcity"

def run(backend:str,frames:int=1000,timeout:int=145):
    if backend not in ("vulkan","d3d12"):
        raise ValueError("Expected vulkan or d3d12")
    if not 100<=frames<=10000:
        raise ValueError("Frame sample size out of range")
    for required in (SCENE,PLAYER,SHARED):
        if not required.exists():raise FileNotFoundError(required)
    OUTPUT.mkdir(parents=True,exist_ok=True)
    (OUTPUT/"logs").mkdir(exist_ok=True)
    report_file=OUTPUT/(backend+".frame_profile.json")
    report_file.unlink(missing_ok=True)
    env=os.environ.copy()
    env.update({
        "NORTHSTARCPP_RENDER_PROVIDER":backend,
        "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt",
        "NORTHSTARCPP_PROFILE_FRAMES":str(frames),
        "NORTHSTARCPP_PROFILE_AUTOSTOP":"1",
        "NORTHSTARCPP_PROFILE_PARTIAL":"1",
        "NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS":"1",
        "NORTHSTARCPP_LOG_DIRECTORY":str(OUTPUT/"logs"),
        "NORTHSTARCPP_PROFILE_REPORT_PATH":str(report_file)
    })
    command=[str(PLAYER),"--explore","--scene",str(SCENE),
             "--shared-assets",str(SHARED)]
    output="", ""
    timed_out=False
    try:
        result=subprocess.run(command,env=env,cwd=PLAYER.parent,
                              capture_output=True,text=True,
                              encoding="utf-8",errors="replace",timeout=timeout)
        stdout,stderr,exit_code=result.stdout,result.stderr,result.returncode
    except subprocess.TimeoutExpired as e:
        timed_out=True
        stdout=e.stdout.decode("utf8","replace") if isinstance(e.stdout,bytes) else (e.stdout or "")
        stderr=e.stderr.decode("utf8","replace") if isinstance(e.stderr,bytes) else (e.stderr or "")
        exit_code=124
    (OUTPUT/(backend+".stdout.log")).write_text(stdout,encoding="utf8")
    (OUTPUT/(backend+".stderr.log")).write_text(stderr,encoding="utf8")
    reports=[]
    for line in stderr.splitlines():
        if '"event":"northstarcpp.frame_profile"' in line:
            try:reports.append(json.loads(line[line.index("{"):]))
            except ValueError:pass
    report=json.loads(report_file.read_text(encoding="utf8")) if report_file.exists() else (reports[-1] if reports else None)
    passed=exit_code==0 and not timed_out and report is not None and report.get("frames")==frames
    result={"backend":backend,"scene":"Projects/KaylaNightCity/main.nscn",
            "frames_requested":frames,"exit_code":exit_code,
            "timed_out":timed_out,"pass":passed,"profile":report,
            "errors":[x for x in stderr.splitlines()
                      if "[ERROR]" in x or "FAIL" in x][-8:]}
    (OUTPUT/(backend+".json")).write_text(json.dumps(result,indent=2),encoding="utf8")
    return result

if __name__=="__main__":
    if len(sys.argv)!=2:
        raise SystemExit("Usage: python profile_timecycle_nightcity.py vulkan|d3d12")
    data=run(sys.argv[1])
    print(json.dumps(data,ensure_ascii=False))
    raise SystemExit(0 if data["pass"] else 1)
