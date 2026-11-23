"""Audit source-verified Cyberpunk benchmark material coverage.

Reports original RED4 bindings, YMAT/YTD integrity, and the most visible
remaining untextured source slots. Does not invent textures or edit assets.
"""
from __future__ import annotations

from collections import Counter
from pathlib import Path
import argparse
import json
import sys

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects"/"CyberpunkRendererBenchmark"
OUT=ROOT/"out"/"qa"/"cyberpunk_material_coverage_report.json"

def audit()->dict:
    sys.path.insert(0,str(ROOT))
    from tools.dev.verify_cp77_benchmark_materials import verify_materials
    from tools.dev.cp77_glb_parts_to_ydr import source_section_index
    scene=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf-8"))
    bindings=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(encoding="utf-8"))["bindings"]
    imported=json.loads((PROJECT/"cp77_full_multilayer_binding_manifest.json").read_text(encoding="utf-8"))
    counts=verify_materials(PROJECT,scene)
    weights=Counter(p["mesh"] for p in scene["placements"])
    unbound=Counter()
    missing_maps=Counter()
    for ref,asset in scene["assets"].items():
        slots=asset.get("source_material_slots",[])
        for index,section in enumerate(asset["original_sections"]):
            ord_=source_section_index(section["mesh_name"],index)
            slot=slots[ord_] if 0<=ord_<len(slots) else ""
            key=ref+"|"+slot
            name=section["material"].partition("@")[2]
            if key not in bindings:
                unbound[(ref,slot,name)]+=weights[ref]
            if name in {"architecture","concrete","metal","signage","glass",
                        "emissive","wood","plastic","decal","props"}:
                missing_maps[(ref,slot,name)]+=weights[ref]
    report={
        "schema":"northstar.cp77.material-coverage-qa.v1",
        "scene":"official_benchmark.nscn",
        "source_materials_only":True,
        "coverage":counts,
        "remaining_unresolved_multilayer_source_slots":len(imported.get("unresolved_slots",{})),
        "unresolved_multilayer_causes":imported.get("unresolved_slots",{}),
        "verified_extra_mask_source_slots":len(imported.get("source_masks_with_unused_extra_layers",{})),
        "unbound_source_materials_ranked_by_placements":[
            {"source_mesh":ref,"source_material_slot":slot,
             "fallback":name,"placed_sections":value}
            for (ref,slot,name),value in unbound.most_common(75)],
        "shared_fallback_materials_ranked_by_placements":[
            {"source_mesh":ref,"source_material_slot":slot,
             "fallback":name,"placed_sections":value}
            for (ref,slot,name),value in missing_maps.most_common(75)],
    }
    return report

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",default=str(OUT))
    args=parser.parse_args()
    result=audit()
    output=Path(args.output)
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    print(json.dumps({
        "report":str(output),"coverage":result["coverage"],
        "unresolved_multilayer":result["remaining_unresolved_multilayer_source_slots"],
        "repaired_extra_masks":result["verified_extra_mask_source_slots"],
        "top_unbound":result["unbound_source_materials_ranked_by_placements"][:3],
    },ensure_ascii=False))
