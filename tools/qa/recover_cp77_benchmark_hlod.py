#!/usr/bin/env python3
"""Extract original benchmark HLOD source sectors without merging into L0.

L1/L2/L3 source sectors are retained separately until distance/occlusion
selection is implemented; unconditional L0+HLOD placement causes duplicates.
"""
from __future__ import annotations
import argparse,json,os,shutil,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
from tools.qa.recover_cp77_benchmark_variant_sectors import inventory,CLI,DOTNET,GAME,ARCHIVES
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_opt_round7"
STAGE=OUT/"hlod_stage"
DEST=PROJECT/"benchmark_hlod_sectors"

def run(apply:bool,timeout:int)->dict:
    variants=[v for v in inventory()["benchmark_variants"] if v["tier"]>0]
    missing=[v for v in variants if not (DEST/Path(v["depot_path"]).with_suffix(
        ".streamingsector.json")).is_file()]
    result={"schema":"northstar.cp77.benchmark-hlod-source.v1",
            "total_hlod_variants":len(variants),
            "missing_before":len(missing),
            "tier_counts":{str(i):sum(v["tier"]==i for v in variants) for i in (1,2,3)},
            "not_merged_into_native_scene":True,
            "render_selection_verified":False,
            "status":"planned"}
    if not apply or not missing:
        result["status"]="planned" if not apply else "already_extracted"
        return result
    STAGE.mkdir(parents=True,exist_ok=True)
    hashfile=OUT/"benchmark_hlod_hashes.txt"
    hashfile.write_text("\n".join(str(fnv1a64(v["depot_path"])) for v in missing)+"\n",
                        encoding="ascii")
    env=os.environ.copy()
    env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
    runs=[]
    for archive in ARCHIVES:
        file=GAME/"archive/pc/content"/archive
        if not file.is_file():continue
        cp=subprocess.run([str(CLI),"unbundle","-p",str(file),"-o",str(STAGE),
                           "--hash",str(hashfile),"-v","Quiet"],
                          cwd=ROOT,env=env,capture_output=True,text=True,
                          encoding="utf8",errors="replace",timeout=timeout)
        runs.append({"archive":archive,"exit":cp.returncode})
        if all((STAGE/Path(v["depot_path"])).is_file() for v in missing):break
    cp=subprocess.run([str(CLI),"convert","s",str(STAGE),"-r",
                       r"\.streamingsector$","-v","Quiet"],cwd=ROOT,env=env,
                      capture_output=True,text=True,encoding="utf8",
                      errors="replace",timeout=timeout)
    runs.append({"archive":"convert","exit":cp.returncode})
    extracted=[]
    for entry in missing:
        source=STAGE/Path(entry["depot_path"]).with_suffix(".streamingsector.json")
        if not source.is_file():continue
        chunk=json.loads(source.read_text(encoding="utf8"))["Data"]["RootChunk"]
        if chunk.get("$type")!="worldStreamingSector" or int(chunk["level"])!=entry["tier"]:
            raise ValueError("HLOD source level mismatch: "+str(source))
        target=DEST/Path(entry["depot_path"]).with_suffix(".streamingsector.json")
        if target.exists():raise FileExistsError(target)
        target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(source,target)
        extracted.append({"depot_path":entry["depot_path"],"tier":entry["tier"],
                          "nodes":len(chunk["nodes"]),
                          "node_placements":len(chunk["nodeData"]["Data"])})
    result.update({"status":"complete" if len(extracted)==len(missing) else "partial",
                   "recovered":extracted,"commands":runs,
                   "remaining":len(missing)-len(extracted)})
    return result

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--timeout",type=int,default=150)
    args=ap.parse_args()
    result=run(args.apply,args.timeout)
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"benchmark_hlod_recovery.json").write_text(
        json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps(result,ensure_ascii=False,indent=2))
    raise SystemExit(2 if result["status"]=="partial" else 0)
