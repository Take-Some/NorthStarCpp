#!/usr/bin/env python3
"""Audit source-backed YMAT/MLMask coverage without guessing missing maps.

Does not mutate native assets; diagnostics are deterministic from the
installed benchmark manifest and the authoritative native YMAT XML.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
import sys
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
DEFAULT_PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"


def audit(project: Path) -> dict:
    manifest=json.loads((project/"official_benchmark_manifest.json").read_text(encoding="utf8"))
    bindings=json.loads((project/"cp77_additional_material_manifest.json").read_text(encoding="utf8")).get("bindings",{})
    full=json.loads((project/"cp77_full_multilayer_binding_manifest.json").read_text(encoding="utf8"))
    library=ET.parse(project/"assets/materials/cp77_official.ymat.xml")
    materials={m.attrib["name"]:m for m in library.findall("./Material")}
    placements=Counter(p["mesh"] for p in manifest["placements"])
    mi=json.loads((project/"cp77_mi_selection.json").read_text(encoding="utf8"))
    mi_bindings=mi.get("source_material_instance_refs",{})
    mi_report=json.loads((project/"cp77_mi_binding_manifest.json").read_text(encoding="utf8"))
    missing_mi=set(mi_report.get("unresolved_external_mi_paths",[]))
    reasons=Counter()
    missing=[]
    represented=0
    for source,asset in sorted(manifest["assets"].items()):
        slots=asset.get("source_material_slots",[])
        for index,section in enumerate(asset["original_sections"]):
            material_ref=section["material"]
            material_name=material_ref.rpartition("@")[2]
            material=materials.get(material_name)
            if material is None:
                raise ValueError(f"Missing native YMAT entry: {material_ref}")
            # Derive the same source-slot ordinal used by the scene builder.
            from tools.dev.cp77_glb_parts_to_ydr import source_section_index
            ordinal=source_section_index(section["mesh_name"],index)
            slot=slots[ordinal] if ordinal<len(slots) else ""
            source_key=source+"|"+slot
            has_base=any(t.attrib.get("slot")=="base_color" for t in
                material.findall("./Textures/Texture"))
            layers=material.findall("./Layers/Layer")
            has_layer_base=any(t.attrib.get("slot")=="base_color" for layer in layers
                for t in layer.findall("./Textures/Texture"))
            if has_base or has_layer_base:
                represented+=1
                continue
            reason=(full.get("unresolved_slots") or {}).get(source_key)
            if not reason:
                if source_key in bindings: reason="source_maps_without_albedo"
                elif not slot: reason="missing_source_material_slot"
                else: reason="no_verified_source_binding"
            source_mi=mi_bindings.get(source_key,"")
            if source_mi in missing_mi and reason=="no_verified_source_binding":
                reason="source_mi_not_exported"
            reasons[reason]+=1
            missing.append({
                "mesh":source,"slot":slot,"native_material":material_name,
                "section_index":index,"placed_instances":placements[source],
                "reason":reason,"source_mi":source_mi
            })
    missing.sort(key=lambda row:(-row["placed_instances"],row["mesh"],row["slot"]))
    return {
        "schema":"northstar.cp77.material_coverage_audit.v1",
        "sections":sum(len(a["original_sections"]) for a in manifest["assets"].values()),
        "sections_with_verified_base_color":represented,
        "sections_without_source_base_color":len(missing),
        "unresolved_by_cause":dict(reasons.most_common()),
        "missing_source_map_examples":missing[:80],
        "unresolved_source_material_slots":len(full.get("unresolved_slots",{})),
        "unresolved_external_mi_paths":len(missing_mi),
        "red4_microblend_parity":False,
        "notes":"No synthetic image substitutions; missing or ambiguous RED4 assets must be imported from their actual sources."
    }


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project",type=Path,default=DEFAULT_PROJECT)
    parser.add_argument("--output",type=Path)
    options=parser.parse_args()
    result=audit(options.project)
    report=json.dumps(result,ensure_ascii=False,indent=2)+"\n"
    if options.output:
        options.output.parent.mkdir(parents=True,exist_ok=True)
        options.output.write_text(report,encoding="utf8")
        print(json.dumps({k:v for k,v in result.items() if k!="missing_source_map_examples"},
                         ensure_ascii=False,indent=2))
    else:
        print(report)
