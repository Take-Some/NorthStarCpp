#!/usr/bin/env python3
"""Bounded RED4 appearance batch extraction from a versioned NorthStar source list.

WolvenKit reads the installed game; never writes into it. Game assets stay in
the ignored TMP staging directory, not a redistributable source bundle.
"""
from pathlib import Path, PureWindowsPath
import argparse, hashlib, json, os, re, subprocess
from tools.qa import recover_cp77_wardrobe_dependencies as dep
ROOT=dep.ROOT
STAGE=dep.STAGE
REGISTRY=STAGE/"source_registry.json"
DEFAULT=ROOT/"tools/qa/cp77_wardrobe_batch_v2.json"
def run(source, game, stage):
    spec=json.loads(source.read_text("utf8"))
    assert spec["schema"]=="northstar.cp77.wardrobe.import-batch.v1"
    items=spec["items"]
    if not 1<=len(items)<=32:raise ValueError("Only 1..32 assets per batch")
    if len({x["stem"] for x in items})!=len(items):raise ValueError("Duplicate source mesh")
    if len({x["id"] for x in items})!=len(items):raise ValueError("Duplicate wardrobe ID")
    registry=json.loads(REGISTRY.read_text("utf8"))["entries"]
    selected=[]
    for item in items:
        matches=[x for x in registry if x["resourceType"]=="mesh" and PureWindowsPath(x["depotPath"]).stem==item["stem"]]
        if len(matches)!=1:raise ValueError("Missing or ambiguous source mesh "+item["stem"])
        selected.append(matches[0].copy())
    cli=dep.TOOL/"10.0.0-beta.1/WolvenKit.CLI.exe"
    env=dict(os.environ,DOTNET_ROOT=str(dep.TOOL/"dotnet10"),DOTNET_ROOT_X64=str(dep.TOOL/"dotnet10"))
    hashes=stage/(spec["name"]+"_hashes.txt")
    stage.mkdir(parents=True,exist_ok=True)
    hashes.write_text("\n".join(dep.fnv(x["depotPath"]) for x in selected)+"\n","ascii")
    for archive_name in sorted({a for x in selected for a in x["archives"]}):
        archive=game/"archive/pc"/archive_name
        if not archive.is_file():raise FileNotFoundError(archive)
        cp=subprocess.run([str(cli),"unbundle",str(archive),"-o",str(stage/"raw"),"--hash",str(hashes),"-v","Quiet"],
                          env=env,capture_output=True,text=True,errors="replace",timeout=100)
        if cp.returncode not in (0,3):raise RuntimeError("Unbundle failed: "+archive_name+" "+cp.stderr[-900:])
    missing=[x["depotPath"] for x in selected if not (stage/"raw"/Path(PureWindowsPath(x["depotPath"]))).is_file()]
    if missing:raise FileNotFoundError("Unbundle missed: "+", ".join(missing))
    # Convert all known meshes; conversion is idempotent and never changes the game.
    cp=subprocess.run([str(cli),"convert","s",str(stage/"raw"),"-r",r"\.mesh$","-v","Quiet"],
                      env=env,capture_output=True,text=True,errors="replace",timeout=100)
    if cp.returncode:raise RuntimeError("CR2W JSON failed "+cp.stdout[-500:])
    for item in selected:
        path=stage/"raw"/Path(PureWindowsPath(item["depotPath"]))
        cp=subprocess.run([str(cli),"export",str(path),"-o",str(stage/"export"),
                           "-gp",str(game),"-v","Quiet"],
                          env=env,capture_output=True,text=True,errors="replace",timeout=90)
        glb=stage/"export"/(path.stem+".glb")
        if cp.returncode or not glb.is_file():raise RuntimeError("GLB failed "+item["depotPath"]+" "+cp.stdout[-500:])
        item.update(sourceSha256=dep.sha(path),glbSha256=dep.sha(glb),
                    metadataExists=path.with_suffix(".mesh.json").is_file(),glbExists=True)
    result={"schema":"northstar.cp77.wardrobe.extracted-batch.v1","batch":spec["name"],
            "gameInstallationUnmodified":True,"extracted":selected}
    manifest=stage/(spec["name"]+".json")
    tmp=manifest.with_suffix(".pending")
    tmp.write_text(json.dumps(result,indent=2)+"\n","utf8")
    os.replace(tmp,manifest)
    print("BATCH_PASS",spec["name"],len(selected),manifest,flush=True)
if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--selection",type=Path,default=DEFAULT)
    ap.add_argument("--game",type=Path,default=dep.GAME)
    ap.add_argument("--stage",type=Path,default=STAGE)
    a=ap.parse_args()
    run(a.selection,a.game,a.stage)
