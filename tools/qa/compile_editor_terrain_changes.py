#!/usr/bin/env python3
"""Compile only changed Qt terrain/editor translation units using CMake's flags.

Avoids rebuilding unrelated D3D12/V8 targets during focused regression QA.
"""
from pathlib import Path
import subprocess,sys
ROOT=Path(__file__).resolve().parents[2]
BUILD=ROOT/"out/build"
TARGETS=("qt_editor_window.cpp","qt_terrain_studio.cpp",
         "qt_editor_window_workspace_signals.cpp")
def main():
    for source in TARGETS:
        obj=f"engine/northstarcpp/CMakeFiles/northstarcpp_editor_qt.dir/modules/editor/{source}.obj"
        query=subprocess.run(["ninja","-C",str(BUILD),"-t","commands",obj],
            capture_output=True,text=True,timeout=25,check=True)
        matches=[line for line in query.stdout.splitlines()
                 if source in line and " -c " in line]
        if len(matches)!=1:
            raise RuntimeError(f"Ambiguous generated compile command for {source}: {len(matches)}")
        result=subprocess.run(matches[0],shell=True,cwd=BUILD,
            capture_output=True,text=True,timeout=125)
        print(source,"PASS" if result.returncode==0 else "FAIL",
              "returncode",result.returncode,flush=True)
        if result.stderr:print(result.stderr[-8000:],flush=True)
        if result.stdout:print(result.stdout[-1300:],flush=True)
        if result.returncode:raise RuntimeError(f"{source} compilation failed")
if __name__=="__main__":main()
