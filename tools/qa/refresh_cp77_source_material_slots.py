#!/usr/bin/env python3
"""Fill missing RED4 source material slot tables from original .mesh metadata.

No inferred slot names. Existing nonempty tables are never overwritten without
explicit review, and source mesh/YDR geometry is not modified.
"""
from __future__ import annotations
import argparse,json,shutil,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools import create_cp77_official_benchmark as official
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_opt_round7"

def run(apply):
    manifest=json.loads(official.REPORT.read_text(encoding="utf8"))
    changed={};conflicts={};missing=0
    for ref,asset in manifest["assets"].items():
        source=official.original_part_materials(ref)
        current=asset.get("source_material_slots",[])
        if not source:
            if not current:missing+=1
            continue
        if current and current!=source:
            conflicts[ref]={"previous":current[:12],"source":source[:12]}
            continue
        if not current:
            changed[ref]=source
    result={"schema":"northstar.cp77.source-material-slot-recovery.v1",
            "status":"planned","source_assets":len(manifest["assets"]),
            "recoverable_meshes":len(changed),
            "recovered_slot_entries":sum(map(len,changed.values())),
            "unresolved_source_meshes":missing,
            "conflicting_existing_tables":len(conflicts),
            "conflicts_sample":dict(list(conflicts.items())[:10])}
    if apply:
        if conflicts:
            raise RuntimeError("Conflicting source material slot tables; refusing overwrite")
        backup=OUT/"material_backup/official_benchmark_manifest_before_slot_refresh.json"
        backup.parent.mkdir(parents=True,exist_ok=True)
        if not backup.exists():shutil.copy2(official.REPORT,backup)
        for ref,slots in changed.items():
            manifest["assets"][ref]["source_material_slots"]=slots
        official.REPORT.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",
                                   encoding="utf8")
        result["status"]="applied"
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"source_material_slot_recovery.json").write_text(
        json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps(result,ensure_ascii=False,indent=2))

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    run(args.apply)
