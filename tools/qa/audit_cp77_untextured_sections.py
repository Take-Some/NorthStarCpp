#!/usr/bin/env python3
"""Read-only provenance audit of untextured CP2077 source mesh sections.

Do not replace original materials by guessed texture aliases. This report
identifies exactly which source slot needs a verified RED4 texture/MLTemplate.
"""
from __future__ import annotations
from collections import Counter,defaultdict
import argparse
import json
import sys
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects"/"CyberpunkRendererBenchmark"

def classify(name: str, source_slot: str) -> str:
    value=(name+" "+source_slot).lower()
    if "decal" in value or "sticker" in value:return "decal_or_sticker"
    if "emiss" in value or "light" in value or "neon" in value:
        return "emissive_or_light"
    if "glass" in value or "transpar" in value:return "glass_or_transparent"
    if "font" in value or "sign" in value or "atlas" in value:
        return "font_or_signage"
    return "other_missing_source_mapping"

def analyze() -> dict:
    sys.path.insert(0,str(ROOT))
    from tools.dev.cp77_glb_parts_to_ydr import source_section_index
    manifest=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(
        encoding="utf8"))
    bindings=json.loads((PROJECT/"cp77_additional_material_manifest.json")
        .read_text(encoding="utf8"))["bindings"]
    ymat=ET.parse(PROJECT/"assets/materials/cp77_official.ymat.xml").getroot()
    refs={entry.attrib["name"]:entry for entry in ymat.findall("Material")}
    placements=Counter(x["mesh"] for x in manifest["placements"])
    data=[]
    by_category=Counter()
    by_original_slot=Counter()
    by_fallback=Counter()
    weighted=Counter()
    supported=0
    for model,resource in manifest["assets"].items():
        slots=resource.get("source_material_slots",[])
        for ordinal,section in enumerate(resource["original_sections"]):
            source_index=source_section_index(section["mesh_name"],ordinal)
            source_slot=slots[source_index] if source_index<len(slots) else ""
            ref=section["material"]
            name=ref.split("@")[-1]
            ymat_record=refs.get(name)
            if ymat_record is None:raise RuntimeError("Missing YMAT "+ref)
            if (ymat_record.findall("./Textures/Texture") or
                ymat_record.findall("./Layers/Layer")):
                supported+=1
                continue
            source_key=model+"|"+source_slot
            category=classify(name,source_slot)
            authored_count=placements[model]
            entry={
                "original_mesh":model,
                "source_slot":source_slot,
                "source_section":section["mesh_name"],
                "source_section_index":source_index,
                "fallback_ymat":ref,
                "asset_file":resource["asset_path"],
                "scene_placements":authored_count,
                "source_binding_available":source_key in bindings,
                "source_glb_sha256":resource.get("source_glb_sha256",""),
                "category":category,
            }
            data.append(entry)
            by_category[category]+=1
            by_original_slot[source_slot]+=1
            by_fallback[name]+=1
            weighted[category]+=authored_count
    return {
        "schema":"northstar.cp77.material_provenance_audit.v1",
        "status":"missing_verified_source_texture_bindings",
        "total_drawable_sections":supported+len(data),
        "untextured_sections":len(data),
        "source_binding_on_untextured":sum(
            item["source_binding_available"] for item in data),
        "untextured_authored_placements":sum(
            item["scene_placements"] for item in data),
        "categories":dict(by_category.most_common()),
        "placed_categories":dict(weighted.most_common()),
        "fallback_ymat":dict(by_fallback.most_common()),
        "top_source_slots":by_original_slot.most_common(30),
        "missing_sections":data,
        "note":("No slot-to-texture remapping is performed without an exact "
                "original RED4 reference and a verified YTD/MLTemplate entry. "
                "Overlays, emissive surfaces and glass must not be replaced "
                "with arbitrary diffuse maps."),
    }

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",type=Path,
        default=ROOT/"out/qa/cp77_opt_round5/source_texture_provenance.json")
    args=parser.parse_args()
    report=analyze()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",
                           encoding="utf8")
    print(json.dumps({key:value for key,value in report.items()
        if key!="missing_sections"},ensure_ascii=False,indent=2))
    print("FULL_REPORT",args.output)

if __name__=="__main__":main()
