#!/usr/bin/env python3
"""Extract the ORIGINAL 03_night_city AlwaysLoaded marker sector resources.

This is a read-only game-archive operation. Files are staged under out/qa,
never merged into the active benchmark scene. It records every NodeRef
containing 'benchmark' and all worldStaticMarkerNode definitions/placements.
"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
from tools.qa.recover_cp77_benchmark_variant_sectors import (
    WORLD_INDEX, CLI, DOTNET, GAME, ARCHIVES
)
OUT=ROOT/"out/qa/cp77_opt_round7/world_marker_source"
TARGET=OUT/"raw"
GAME_ROOT="base\\worlds\\03_night_city\\_compiled\\default"

def extract(timeout=170):
    block=json.loads(WORLD_INDEX.read_text(encoding="utf8"))["Data"]["RootChunk"]
    descriptors=[x for x in block["descriptors"] if x.get("category")=="AlwaysLoaded"]
    paths=[x["data"]["DepotPath"]["$value"] for x in descriptors]
    if not paths:
        raise ValueError("No original AlwaysLoaded sector descriptors")
    OUT.mkdir(parents=True,exist_ok=True)
    hashes=OUT/"always_loaded_hashes.txt"
    hashes.write_text("\n".join(str(fnv1a64(x)) for x in paths)+"\n",encoding="ascii")
    TARGET.mkdir(parents=True,exist_ok=True)
    env=os.environ.copy()
    env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
    commands=[]
    for archive in ARCHIVES:
        file=GAME/"archive/pc/content"/archive
        if not file.is_file():continue
        cmd=[str(CLI),"unbundle","-p",str(file),"-o",str(TARGET),
             "--hash",str(hashes),"-v","Quiet"]
        r=subprocess.run(cmd,cwd=ROOT,env=env,capture_output=True,
                         encoding="utf8",errors="replace",timeout=timeout)
        commands.append({"archive":archive,"returncode":r.returncode,
                         "stderr":r.stderr[-1000:]})
        if all((TARGET/Path(p)).is_file() for p in paths):
            break
    if any((TARGET/Path(p)).is_file() for p in paths):
        r=subprocess.run([str(CLI),"convert","s",str(TARGET),"-r",
                          r"\.streamingsector$","-v","Quiet"],
                         cwd=ROOT,env=env,capture_output=True,
                         encoding="utf8",errors="replace",timeout=timeout)
        commands.append({"convert_returncode":r.returncode,"stderr":r.stderr[-1400:]})
    return paths,commands

def inspect(paths):
    result=[]
    for depot in paths:
        file=TARGET/Path(depot).with_suffix(".streamingsector.json")
        if not file.is_file():
            result.append({"depot_path":depot,"status":"NOT_EXTRACTED"})
            continue
        data=json.loads(file.read_text(encoding="utf8"))["Data"]["RootChunk"]
        refs=[ref.get("$value","") for ref in data.get("nodeRefs",[])]
        nodes=data.get("nodes",[])
        placements=data.get("nodeData",{}).get("Data",[])
        marker_nodes=[{"node_index":i,"node_type":n.get("Data",{}).get("$type")}
                      for i,n in enumerate(nodes)
                      if "Marker" in n.get("Data",{}).get("$type","")]
        benchmark_refs=[{"node_ref_index":i,"node_ref":r} for i,r in enumerate(refs)
                        if "benchmark" in str(r).lower() or "sm_scene" in str(r).lower()]
        # Source NodeRef registration by itself does not prove the transform;
        # correlate to nodeData using a separate evidence-backed association.
        result.append({"depot_path":depot,"status":"SOURCE_READ",
                       "registered_node_refs":len(refs),
                       "node_definitions":len(nodes),
                       "node_placements":len(placements),
                       "marker_nodes":marker_nodes,
                       "benchmark_node_refs":benchmark_refs,
                       "source_json":str(file)})
    return result

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--timeout",type=int,default=170)
    args=ap.parse_args()
    if args.apply:
        paths,commands=extract(args.timeout)
    else:
        world=json.loads(WORLD_INDEX.read_text(encoding="utf8"))["Data"]["RootChunk"]
        paths=[x["data"]["DepotPath"]["$value"] for x in world["descriptors"]
               if x.get("category")=="AlwaysLoaded"]
        commands=[]
    rows=inspect(paths)
    report={"schema":"northstar.cp77.always-loaded-marker-extraction.v1",
            "status":"PRESENT" if all(x["status"]=="SOURCE_READ" for x in rows)
                     else "PARTIAL",
            "source_archive_commands":commands,
            "sectors":rows}
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"always_loaded_marker_audit.json").write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps(report,ensure_ascii=False,indent=2))
    return 0 if report["status"]=="PRESENT" else 2

if __name__=="__main__":
    raise SystemExit(main())
