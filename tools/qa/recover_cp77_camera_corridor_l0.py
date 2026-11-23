#!/usr/bin/env python3
"""Audit/extract provisional RED4 camera-corridor L0 sectors.

The camera marker is not yet source-verified: distance ranking is provisional.
--max-batch bounds extraction transaction size, NEVER total scene geometry.
Never merges sectors into active NEF8 scene automatically.
"""
from __future__ import annotations
import argparse,json,math,os,shutil,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
from tools.qa.recover_cp77_benchmark_variant_sectors import WORLD_INDEX,CLI,DOTNET,GAME,ARCHIVES
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
DEST=PROJECT/"benchmark_elcoyote_sectors"
OUT=ROOT/"out/qa/cp77_opt_round7"
STAGE=OUT/"corridor_l0_stage"
CAMERA=PROJECT/"assets/cinematics/cp77_official_benchmark.camera-cutscene.json"
ORIGIN=(-1260.774536,-981.771790,11.589195)
CAMERA_MANIFEST=PROJECT/"official_benchmark_camera_manifest.json"

def marker_verified():
    report=json.loads(CAMERA_MANIFEST.read_text(encoding="utf8"))
    return bool(report.get("source_marker_world_transform_verified")
                and report.get("source_marker_world_rotation_verified")
                and report.get("source_marker_provenance",{}).get("source_sha256"))

def camera_points():
    document=json.loads(CAMERA.read_text(encoding="utf8"))
    frames=[k["position"] for shot in document["shots"] for k in shot["track"]["keyframes"]]
    return [(ORIGIN[0]+p[0],ORIGIN[1]-p[2]) for p in frames[::15]]

def inventory():
    block=json.loads(WORLD_INDEX.read_text(encoding="utf8"))["Data"]["RootChunk"]
    points=camera_points()
    result=[]
    for descriptor in block["descriptors"]:
        ref=descriptor["data"]["DepotPath"].get("$value","")
        if descriptor.get("category")!="Exterior" or not ref.endswith("_0_0.streamingsector"):
            continue
        box=descriptor["streamingBox"]
        lo=box["Min"];hi=box["Max"]
        distance=min(math.hypot(max(lo["X"]-p[0],0,p[0]-hi["X"]),
                                max(lo["Y"]-p[1],0,p[1]-hi["Y"])) for p in points)
        result.append({"depot_path":ref,"distance_to_camera_aabb_m":round(distance,3),
                       "present":(DEST/Path(ref).with_suffix(".streamingsector.json")).is_file()})
    result.sort(key=lambda x:(x["distance_to_camera_aabb_m"],x["depot_path"]))
    return result

def recover(selected,timeout):
    if not selected:return []
    STAGE.mkdir(parents=True,exist_ok=True)
    hashes=OUT/"camera_corridor_l0_hashes.txt"
    hashes.write_text("\n".join(str(fnv1a64(x["depot_path"])) for x in selected)+"\n",
                      encoding="ascii")
    env=os.environ.copy();env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
    for archive in ARCHIVES:
        file=GAME/"archive/pc/content"/archive
        if not file.is_file():continue
        subprocess.run([str(CLI),"unbundle","-p",str(file),"-o",str(STAGE),
                        "--hash",str(hashes),"-v","Quiet"],
                       cwd=ROOT,env=env,capture_output=True,text=True,
                       encoding="utf8",errors="replace",timeout=timeout)
        if all((STAGE/Path(x["depot_path"])).is_file() for x in selected):break
    cp=subprocess.run([str(CLI),"convert","s",str(STAGE),"-r",
                       r"\.streamingsector$","-v","Quiet"],cwd=ROOT,env=env,
                      capture_output=True,text=True,encoding="utf8",
                      errors="replace",timeout=timeout)
    imported=[]
    for entry in selected:
        source=STAGE/Path(entry["depot_path"]).with_suffix(".streamingsector.json")
        if not source.is_file():continue
        chunk=json.loads(source.read_text(encoding="utf8"))["Data"]["RootChunk"]
        if chunk.get("$type")!="worldStreamingSector" or int(chunk.get("level",-1))!=0:
            raise ValueError("Wrong L0 sector: "+str(source))
        target=DEST/Path(entry["depot_path"]).with_suffix(".streamingsector.json")
        if target.is_file():continue
        target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(source,target)
        imported.append({"depot_path":entry["depot_path"],"node_definitions":len(chunk["nodes"]),
                         "node_placements":len(chunk["nodeData"]["Data"])})
    return imported

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--radius",type=float,default=0.01,
                    help="Max AABB distance to provisional camera path in metres")
    ap.add_argument("--max-batch",type=int,default=16)
    ap.add_argument("--timeout",type=int,default=150)
    args=ap.parse_args()
    if args.radius<0 or args.max_batch<1:ap.error("Invalid corridor batch")
    entries=inventory()
    relevant=[x for x in entries if x["distance_to_camera_aabb_m"]<=args.radius]
    missing=[x for x in relevant if not x["present"]]
    selected=missing[:args.max_batch]
    imported=recover(selected,args.timeout) if args.apply else []
    result={
        "schema":"northstar.cp77.camera-corridor.v2",
        "camera_marker_verified":marker_verified(),
        "source_camera_poses":2100,
        "camera_far_plane_m":700,
        "selection_radius_m":args.radius,
        "source_l0_world_sector_count":len(entries),
        "coverage":{
            str(radius):{"sectors":sum(x["distance_to_camera_aabb_m"]<=radius for x in entries),
                         "missing":sum(x["distance_to_camera_aabb_m"]<=radius and not x["present"] for x in entries)}
            for radius in (0.01,100,185,250,350,500,700)},
        "relevant":len(relevant),
        "missing_before":len(missing),
        "selected_batch":len(selected),
        "selected_paths":[x["depot_path"] for x in selected],
        "extracted_l0":imported,
        "not_merged_into_scene":True,
        "source_inventory_only":True,
        "status":"complete" if args.apply and len(imported)==len(selected)
                 else "partial" if args.apply else "planned",
    }
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"camera_corridor_l0_coverage.json").write_text(
        json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({k:v for k,v in result.items() if k!="selected_paths"},
                     ensure_ascii=False,indent=2))
    return 2 if result["status"]=="partial" else 0

if __name__=="__main__":
    raise SystemExit(main())
