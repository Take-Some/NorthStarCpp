#!/usr/bin/env python3
"""Offline P0 milestone QA: native CTest + Vulkan/HLSL Hi-Z shader compilation.

This gate validates *shader and graph preparation*, NOT live GPU occlusion.
Optional --runtime runs 1000-frame KaylaNightCity profiles on both providers.
Never replaces dist DLLs or starts concurrent builds.
"""
from __future__ import annotations
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/"out/qa/frame_qos_p0"
GATE=OUT/"qa_gate.json"
SOURCES={
    "vulkan":"engine/northstarcpp/builtInShaders/vulkan/occlusion/hiz_reduce.comp",
    "d3d12_hlsl":"engine/northstarcpp/builtInShaders/d3d12/occlusion/hiz_reduce.hlsl"
}
TEST_PATTERN=(
    "^(northstarcpp_hiz_pyramid_graph|northstarcpp_frame_qos_visibility|"
    "northstarcpp_scene_async_vfs|northstarcpp_frame_profiler|"
    "northstarcpp_render_graph|northstarcpp_asset_streaming_internal)$"
)

def command(args:list[str],timeout:int=85)->dict:
    try:
        proc=subprocess.run(args,cwd=ROOT,capture_output=True,text=True,
                            encoding="utf8",errors="replace",timeout=timeout)
        return {"command":args,"exit_code":proc.returncode,"pass":proc.returncode==0,
                "stdout_tail":proc.stdout[-2000:],"stderr_tail":proc.stderr[-1500:]}
    except (OSError,subprocess.TimeoutExpired) as error:
        return {"command":args,"pass":False,"error":str(error)}

def main()->int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime",action="store_true",
                        help="also run 1000-frame scene on Vulkan and D3D12")
    args=parser.parse_args()
    OUT.mkdir(parents=True,exist_ok=True)
    results={"date_utc":datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "scope":"source/smoke/shader compilation, not GPU Hi-Z production acceptance",
        "test":command(["ctest","--test-dir","out/build","-R",TEST_PATTERN,
                         "--output-on-failure"],timeout=70),
        "shaders":{},"gpu_hiz_execution_verified":False}
    validator=shutil.which("glslangValidator")
    for key,path in SOURCES.items():
        file=ROOT/path
        obj=OUT/(key+".spv")
        base=[validator or "glslangValidator","-V"]
        base+=(["-D","-S","comp","-e","main"] if key=="d3d12_hlsl"
               else ["-S","comp"])
        result=command(base+["-o",str(obj),str(file)],timeout=25) if validator else {
            "pass":False,"error":"glslangValidator unavailable"}
        if file.exists():
            result["source_sha256"]=hashlib.sha256(file.read_bytes()).hexdigest()
        if result["pass"] and obj.exists():
            result["spirv_bytes"]=obj.stat().st_size
        results["shaders"][key]=result
    if args.runtime:
        import importlib.util
        location=ROOT/"tools/qa/profile_timecycle_nightcity.py"
        spec=importlib.util.spec_from_file_location("timecycle_runtime",location)
        assert spec and spec.loader
        module=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        module.OUTPUT=OUT/"runtime"
        results["runtime"]={}
        for backend in ("vulkan","d3d12"):
            try:
                result=module.run(backend,frames=1000,timeout=150)
                profile=result.get("profile") or {}
                results["runtime"][backend]={
                    "pass":result["pass"],"exit_code":result["exit_code"],
                    "frames":profile.get("frames"),"qos":profile.get("qos"),
                    "metrics":profile.get("metrics"),
                    "errors":result["errors"]}
            except Exception as ex:
                results["runtime"][backend]={"pass":False,"error":str(ex)}
    results["functional_gate_pass"]=bool(results["test"]["pass"] and all(
        x["pass"] for x in results["shaders"].values()) and
        (not args.runtime or all(x["pass"] for x in results["runtime"].values())))
    results["production_gate"]="BLOCKED: GPU command recording, async Hi-Z query, "
    results["production_gate"]+="depth history, GPU upload/VRAM budgets and Qt Editor acceptance pending"
    GATE.write_text(json.dumps(results,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({
        "functional_gate_pass":results["functional_gate_pass"],
        "tests_pass":results["test"]["pass"],
        "shaders":{k:v["pass"] for k,v in results["shaders"].items()},
        "runtime":{k:v["pass"] for k,v in results.get("runtime",{}).items()},
        "production_gate":results["production_gate"],
        "report":str(GATE.relative_to(ROOT))},ensure_ascii=False))
    return 0 if results["functional_gate_pass"] else 1

if __name__=="__main__":
    sys.exit(main())
