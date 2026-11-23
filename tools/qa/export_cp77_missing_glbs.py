#!/usr/bin/env python3
"""Isolated, source-addressed WolvenKit export for missing benchmark meshes.

Unlike a bulk directory export, failures in one RED4 .mesh cannot prevent
all later files from being exported. GLBs are saved at their exact depot
paths, so identically named models cannot overwrite one another.
"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RAW=PROJECT/"cp77_missing_raw"
EXPORTED=PROJECT/"cp77_missing_export"
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
GAME=Path(r"C:\Games\Cyberpunk 2077")
DOTNET=ROOT/"out/tools/dotnet"
LOGS=ROOT/"out/qa/cp77_glb_export"

def candidates():
    sys.path.insert(0,str(ROOT))
    from tools.qa.extract_cp77_missing_geometry import inventory
    return [entry for entry in inventory()["missing"]
            if not entry["exported_glb"] and
               (RAW/Path(entry["depot_mesh"]).with_suffix(".mesh")).is_file()]

def run(args):
    possible=candidates()
    chosen=possible[args.start:args.start+args.count] if args.count else possible[args.start:]
    if not chosen:return {"status":"empty","possible":len(possible)}
    LOGS.mkdir(parents=True,exist_ok=True)
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    if not args.apply:
        return {"status":"planned","possible":len(possible),
                "selected":len(chosen),
                "source_placements":sum(x["instances"] for x in chosen),
                "sample":[v["depot_mesh"] for v in chosen[:8]]}
    batches=[]
    current=[];names=set()
    for item in chosen:
        name=Path(item["depot_mesh"]).stem.casefold()
        if current and (len(current)>=args.batch_size or name in names):
            batches.append(current)
            current=[];names=set()
        current.append(item);names.add(name)
    if current:batches.append(current)
    successes=[]
    failures=[]
    output=[]
    start=time.perf_counter()
    for batch_no,batch in enumerate(batches):
        stage=LOGS/f"stage_{int(start*1000)}_{batch_no}"
        stage.mkdir(parents=True,exist_ok=True)
        sources=[RAW/Path(item["depot_mesh"]).with_suffix(".mesh") for item in batch]
        command=[str(CLI),"export",*map(str,sources),"-o",str(stage),
                 "-gp",str(GAME),"-v","Quiet"]
        try:
            cp=subprocess.run(command,env=env,cwd=ROOT,timeout=args.timeout,
                              text=True,encoding="utf-8",errors="replace",
                              stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            code=cp.returncode
            stdout=cp.stdout[-800:]
            stderr=cp.stderr[-800:]
        except subprocess.TimeoutExpired as ex:
            code=124
            stdout=""
            stderr="WolvenKit batch timed out"
        generated={file.stem.casefold():file for file in stage.rglob("*.glb")}
        for item in batch:
            ref=item["depot_mesh"]
            src=generated.get(Path(ref).stem.casefold())
            if not src or not src.is_file() or not src.stat().st_size:
                failures.append(ref)
                continue
            target=EXPORTED/Path(ref).with_suffix(".glb")
            if target.exists():
                # Previous successful import; do not replace source provenance.
                successes.append(ref)
                continue
            target.parent.mkdir(parents=True,exist_ok=True)
            os.replace(src,target)
            successes.append(ref)
        output.append({"batch":batch_no,"requested":len(batch),
                       "exported":sum(v["depot_mesh"] in successes for v in batch),
                       "exit":code,"stderr":stderr,"stdout":stdout})
    result={"status":"complete" if not failures else "partial",
            "selected":len(chosen),"success":len(successes),
            "failed":len(failures),
            "source_placements_recovered":sum(
                item["instances"] for item in chosen
                if item["depot_mesh"] in successes),
            "elapsed_seconds":round(time.perf_counter()-start,2),
            "failed_sources":failures,"batch_results":output}
    (LOGS/"last_export.json").write_text(
        json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return result

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--start",type=int,default=0)
    ap.add_argument("--count",type=int,default=0,
                    help="Number of missing files; zero selects all")
    ap.add_argument("--batch-size",type=int,default=24)
    ap.add_argument("--timeout",type=int,default=120)
    args=ap.parse_args()
    if args.start<0 or args.count<0 or not 1<=args.batch_size<=100:
        ap.error("Invalid batch bounds")
    result=run(args)
    print(json.dumps(result,ensure_ascii=False,indent=2))
