#!/usr/bin/env python3
"""High-coverage extraction queue for still-missing original RED4 instanced meshes."""
from __future__ import annotations
import argparse
from collections import Counter
import json
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.cp77_instanced_sector import instanced_rows
from tools.create_cp77_official_benchmark import resource_export_path
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
REPORT=PROJECT/"cp77_missing_instanced_mesh_selection.json"

def plan(limit=100):
    rows,_=instanced_rows()
    missing=Counter(x["mesh"] for x in rows if not resource_export_path(x["mesh"]).is_file())
    def weight(name):
        return 2. if ("\\architecture\\" in name.lower() or "\\street\\" in name.lower()) else 1.
    selected=sorted(missing,key=lambda x:(-missing[x]*weight(x),-missing[x],x))[:limit]
    report={"schema":"northstar.cp77.missing-world-instancing-source.v1",
            "selected":selected,"selected_instance_count":sum(missing[x] for x in selected),
            "remaining_unique_meshes":len(missing),
            "remaining_instances":sum(missing.values()),
            "source_frequency":{x:missing[x] for x in selected},
            "selection_weight":"architecture/street prioritized; every path is original game source"}
    REPORT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {k:report[k] for k in ("selected_instance_count","remaining_instances",
                                    "remaining_unique_meshes")}|{"selected_meshes":len(selected)}

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--count",type=int,default=100)
    a=p.parse_args()
    print(json.dumps(plan(a.count),ensure_ascii=False,indent=2))
