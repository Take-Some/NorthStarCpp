#!/usr/bin/env python3
"""Recover original CP2077 meshes with verified RED4 FNV-1a archive hashes.

Uses WolvenKit's --hash file to avoid fragile long basename regexes.
The game installation is read-only. All exports remain ignored by Git.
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
GAME=Path(r"C:\Games\Cyberpunk 2077")
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=ROOT/"out/tools/dotnet"
RAW=PROJECT/"cp77_missing_raw"
EXPORTED=PROJECT/"cp77_missing_export"
REPORTS=ROOT/"out/qa/cp77_original_mesh_recovery"
ARCHIVES=("basegame_3_nightcity.archive","basegame_4_gamedata.archive",
          "basegame_4_appearance.archive","basegame_1_engine.archive")

def fnv1a64(ref:str)->int:
    result=14695981039346656037
    for byte in ref.lower().encode("utf-8"):
        result=((result^byte)*1099511628211)&0xffffffffffffffff
    return result

def inventory():
    sys.path.insert(0,str(ROOT))
    from tools.qa.extract_cp77_missing_geometry import inventory
    return [x for x in inventory()["missing"] if not x["exported_glb"]]

def run(args):
    if not CLI.exists():raise FileNotFoundError(CLI)
    if args.start<0 or args.count<0:raise ValueError("Nonnegative start/count required")
    candidates=inventory()
    selected=candidates[args.start:args.start+args.count] if args.count else candidates[args.start:]
    if not selected:return {"status":"nothing_to_extract","total_missing":len(candidates)}
    REPORTS.mkdir(parents=True,exist_ok=True)
    RAW.mkdir(parents=True,exist_ok=True)
    EXPORTED.mkdir(parents=True,exist_ok=True)
    key=f"hash_{args.start}_{len(selected)}"
    hashlist=REPORTS/(key+".txt")
    hashlist.write_text("\n".join(str(fnv1a64(v["depot_mesh"])) for v in selected)+"\n",
                        encoding="ascii")
    if not args.apply:
        return {"status":"planned","selected":len(selected),
                "source_placements":sum(v["instances"] for v in selected),
                "hashlist":str(hashlist),"total_missing":len(candidates)}
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    tasks=[]
    if args.phase in ("unbundle","all"):
        for archive in ARCHIVES:
            source=GAME/"archive/pc/content"/archive
            if source.exists():
                tasks.append((archive,[str(CLI),"unbundle","-p",str(source),
                              "-o",str(RAW),"--hash",str(hashlist),"-v","Quiet"]))
    if args.phase in ("convert","all"):
        tasks.append(("convert",[str(CLI),"convert","s",str(RAW),
                                 "-r",r"\.mesh$","-v","Quiet"]))
    if args.phase in ("export","all"):
        tasks.append(("export",[str(CLI),"export",str(RAW),
                                 "-o",str(EXPORTED),"-gp",str(GAME),
                                 "-v","Quiet"]))
    results=[]
    started=time.perf_counter()
    for name,command in tasks:
        try:
            cp=subprocess.run(command,cwd=ROOT,env=env,timeout=args.timeout,
                              encoding="utf-8",errors="replace",
                              stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            status=cp.returncode
            out=cp.stdout
            err=cp.stderr
        except subprocess.TimeoutExpired as ex:
            status=124
            out=ex.stdout.decode("utf-8",errors="replace") if isinstance(ex.stdout,bytes) else ex.stdout or ""
            err=ex.stderr.decode("utf-8",errors="replace") if isinstance(ex.stderr,bytes) else ex.stderr or ""
        results.append({"step":name,"exit_code":status,
                        "stdout":out[-1800:],"stderr":err[-1200:]})
        if status not in (0,3):break
    verified=sum((EXPORTED/Path(v["depot_mesh"]).with_suffix(".glb")).is_file()
                 for v in selected)
    raw=sum((RAW/Path(v["depot_mesh"]).with_suffix(".mesh")).is_file()
            for v in selected)
    result={"status":"complete" if all(x["exit_code"]==0 for x in results)
            else "partial","selected":len(selected),
            "raw_verified":raw,"glb_verified":verified,
            "elapsed_seconds":round(time.perf_counter()-started,2),
            "step_results":results,"hashlist":str(hashlist)}
    (REPORTS/(key+"_"+args.phase+".json")).write_text(
        json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return result

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    parser.add_argument("--start",type=int,default=0)
    parser.add_argument("--count",type=int,default=200,help="0 = all remaining")
    parser.add_argument("--phase",choices=["all","unbundle","convert","export"],default="all")
    parser.add_argument("--timeout",type=int,default=180,help="Timeout per archive/tool invocation")
    args=parser.parse_args()
    print(json.dumps(run(args),ensure_ascii=False,indent=2))
