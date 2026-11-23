#!/usr/bin/env python3
"""Build ONLY the RED4 vehicle animation CPU smoke executable from generated commands.
Work around locked Ninja manifest without modifying engine or build metadata.
"""
import subprocess,os
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
BUILD=ROOT/"out/build"
TARGET="northstarcpp_cp77_vehicle_door_clip_smoke"
commands=subprocess.run(["ninja","-C",str(BUILD),"-t","commands",TARGET],
    text=True,capture_output=True,timeout=23,check=True).stdout.splitlines()
compile=next(v for v in commands if "cp77_vehicle_door_animation_smoke.cpp" in v and " -c " in v)
link=next(v for v in commands if " -o "+TARGET+".exe" in v)
rc="engine/northstarcpp/CMakeFiles/"+TARGET+".dir/__/__/generated/fileinfo/"+TARGET+".rc.obj"
link=link.replace(rc+" ","")
for kind,cmd in (("compile",compile),("link",link)):
    result=subprocess.run(cmd,cwd=BUILD,shell=True,text=True,
                          capture_output=True,timeout=65)
    print(kind,"returncode",result.returncode)
    print(result.stdout[-500:],result.stderr[-2000:])
    if result.returncode:raise RuntimeError("RED4 CPU smoke "+kind+" failed")
print("BINARY",BUILD/(TARGET+".exe"))
