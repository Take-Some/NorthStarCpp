#!/usr/bin/env python3
"""Recover exactly referenced missing RED4 meshes from an installed, owned game.

Resolves all missing source instances before selecting an extraction batch.
No proxy meshes, mesh-count caps, or guessing source paths. For large archives,
--start/--count control ONLY the extraction transaction size; repeat all pages.
The installed game archives are read-only and assets stay locally gitignored.
"""
from __future__ import annotations
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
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
REPORT=ROOT/"out/qa/cp77_missing_geometry_inventory.json"
ARCHIVES=("basegame_3_nightcity.archive","basegame_4_gamedata.archive",
          "basegame_4_appearance.archive")

def inventory()->dict:
    sys.path.insert(0,str(ROOT))
    import tools.create_cp77_official_benchmark as official
    from tools.dev.cp77_instanced_sector import instanced_rows
    from tools.dev.cp77_entity_visual_actors import actor_visual_rows
    official.configure()
    original=json.loads(official.REPORT.read_text(encoding="utf-8"))
    imported=set(original["assets"])
    groups={
        "plain":official.source.instances(),
        "instanced":instanced_rows(official.SOURCE,official.RED_ORIGIN,official.RANGE)[0],
        "actors":actor_visual_rows(official.SOURCE,official.RED_ORIGIN,official.RANGE)[0],
    }
    omitted=Counter()
    source_groups={}
    for group,rows in groups.items():
        for item in rows:
            ref=item["mesh"]
            if ref not in imported:
                omitted[ref]+=1
                source_groups.setdefault(ref,Counter())[group]+=1
    def priority(item):
        ref,count=item
        category=ref.lower()
        # Prioritize visual mass without excluding smaller, lower-ranked files.
        importance=(3 if "\\architecture\\" in category else
                    2 if "\\street\\" in category or
                         "\\public_utility\\" in category else 1)
        return (-count*importance,-count,ref)
    ranked=sorted(omitted.items(),key=priority)
    result=[]
    for ref,count in ranked:
        glb=official.resource_export_path(ref)
        result.append({
            "depot_mesh":ref,"instances":count,
            "source_types":dict(source_groups[ref]),
            "exported_glb":str(glb) if glb.exists() else None,
        })
    return {
        "schema":"northstar.cp77.missing-original-meshes.v1",
        "target_scene":"official_benchmark.nscn",
        "missing_instances":sum(omitted.values()),
        "missing_unique_meshes":len(omitted),
        "already_exported_meshes":sum(bool(v["exported_glb"]) for v in result),
        "missing":result,
    }

def execute(start:int,count:int,skip_unbundle:bool)->dict:
    report=inventory()
    candidates=[entry for entry in report["missing"] if not entry["exported_glb"]]
    selected=candidates[start:start+count] if count else candidates[start:]
    if not selected:return {"status":"nothing_to_extract","total_missing":len(candidates)}
    if not CLI.is_file() or not (DOTNET/"dotnet.exe").is_file():
        raise FileNotFoundError("Local WolvenKit CLI or .NET runtime not installed")
    if not (GAME/"archive/pc/content").is_dir():
        raise FileNotFoundError("Installed Cyberpunk 2077 archive directory missing")
    regex="(?i)(?:^|[\\\\/])(?:"+"|".join(
        re.escape(Path(v["depot_mesh"]).name) for v in selected)+")$"
    if len(regex)>24000:
        raise ValueError("Extraction batch too large for Windows command line; use --count")
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    RAW.mkdir(parents=True,exist_ok=True)
    EXPORTED.mkdir(parents=True,exist_ok=True)
    commands=[]
    if not skip_unbundle:
        for name in ARCHIVES:
            archive=GAME/"archive/pc/content"/name
            if archive.is_file():
                commands.append([str(CLI),"unbundle","-p",str(archive),
                                 "-o",str(RAW),"-r",regex,"-v","Quiet"])
    commands.append([str(CLI),"convert","s",str(RAW),"-r",r"\.mesh$",
                     "-v","Quiet"])
    commands.append([str(CLI),"export",str(RAW),"-o",str(EXPORTED),
                     "-gp",str(GAME),"-v","Quiet"])
    starts=time.monotonic()
    results=[]
    for cmd in commands:
        child=subprocess.run(cmd,cwd=str(ROOT),env=env,text=True,
                             encoding="utf-8",errors="replace",
                             stdout=subprocess.PIPE,stderr=subprocess.PIPE,
                             timeout=240)
        results.append({"command":cmd[1],"archive":Path(cmd[3]).name
                        if cmd[1]=="unbundle" else None,
                        "exit_code":child.returncode,
                        "stderr":child.stderr[-1100:],
                        "stdout":child.stdout[-1100:]})
        if child.returncode:
            break
    discovered=sum((EXPORTED/Path(v["depot_mesh"]).with_suffix(".glb")).is_file()
                   for v in selected)
    return {"status":"finished" if all(x["exit_code"]==0 for x in results)
            else "partial_export" if discovered else "failed",
            "selected":len(selected),"new_glb":discovered,
            "duration_seconds":round(time.monotonic()-starts,2),
            "results":results}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true",
                        help="Run WolvenKit instead of producing the inventory")
    parser.add_argument("--start",type=int,default=0)
    parser.add_argument("--count",type=int,default=90,
                        help="One transaction's size; 0 means all remaining")
    parser.add_argument("--skip-unbundle",action="store_true")
    args=parser.parse_args()
    if args.start<0 or args.count<0:parser.error("start/count must be nonnegative")
    report=inventory()
    REPORT.parent.mkdir(parents=True,exist_ok=True)
    REPORT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",
                      encoding="utf-8")
    if args.apply:
        result=execute(args.start,args.count,args.skip_unbundle)
    else:
        required=[v for v in report["missing"] if not v["exported_glb"]]
        result={"status":"inventory","missing_unique":report["missing_unique_meshes"],
                "missing_instances":report["missing_instances"],
                "already_exported":report["already_exported_meshes"],
                "needs_export":len(required),
                "selected_for_next_batch":required[args.start:args.start+args.count][:8],
                "inventory_path":str(REPORT)}
    print(json.dumps(result,ensure_ascii=False,indent=2))
    return 0 if not args.apply or result["status"] in (
        "finished","partial_export","nothing_to_extract") else 1

if __name__=="__main__":
    raise SystemExit(main())
