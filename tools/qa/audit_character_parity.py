#!/usr/bin/env python3
"""Read-only parity gate for source-backed NorthStar NPC assemblies."""
from pathlib import Path
import hashlib
import json
import argparse
import sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
VARIANTS=SHARED/"characters/humanoid/variants"
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def inspect():
    rows=[]
    for descriptor in sorted(VARIANTS.glob("*/assembly.json")):
        d=json.loads(descriptor.read_text("utf8"))
        blockers=[]
        for prop in ("runtimeModel","materialLibrary","textureDictionary"):
            rel=d.get(prop)
            if not rel or not (SHARED/rel).is_file():
                blockers.append("missing_"+prop)
            elif prop=="runtimeModel" and (SHARED/rel).read_bytes()[:4]!=b"NEF8":
                blockers.append("invalid_model_magic")
        # Validate XML material identities and referenced native dictionaries.
        import xml.etree.ElementTree as ET
        library=d.get("materialLibrary","")
        source_xml=(SHARED/library).with_suffix(".ymat.xml") if library else None
        if source_xml is None or not source_xml.is_file():
            blockers.append("material_xml_missing")
        else:
            try:
                rootxml=ET.parse(source_xml).getroot()
                definitions={m.get("name"):m for m in rootxml.findall("Material")}
                for part in d.get("parts",[]):
                    name=part.get("material","").split("@")[-1]
                    # External shared materials are validated by their own owners.
                    if part.get("material","").split("@")[0] == library and name not in definitions:
                        blockers.append("material_member_missing")
                for m in definitions.values():
                    surface=m.find("Surface")
                    if m.get("name","").startswith("hair"):
                        if surface is None or surface.get("blend")!="masked":
                            blockers.append("hair_alpha_mode_invalid")
                    textures=m.find("Textures")
                    if textures is None:
                        blockers.append("material_textures_missing")
                        continue
                    for tex in textures.findall("Texture"):
                        ref=tex.get("ref","")
                        if ".ytd@" not in ref or not (SHARED/ref.split("@")[0]).is_file():
                            blockers.append("texture_dictionary_reference_missing")
            except (ET.ParseError,OSError,ValueError):
                blockers.append("material_xml_invalid")
        if not d.get("gpuVisualVerified",False):
            blockers.append("gpu_visual_unverified")
        if not d.get("red4_mlmask_parity",False):
            blockers.append("multilayer_parity_unverified")
        for part in d.get("parts",[]):
            if part.get("vertices",0)<=0 or part.get("triangles",0)<=0:
                blockers.append("empty_mesh_section")
            ref=part.get("material","")
            if ".ymat@" not in ref or not ref.startswith("characters/"):
                blockers.append("invalid_material_reference")
        source=d.get("sourceParts",{})
        hair=source.get("hair")
        if hair in ("pixie_hair","canonical_hair"):
            blockers.append("source_hair_joint_retarged")
        if not d.get("hairRigFidelityVerified",False):
            blockers.append("hair_rig_visual_fidelity_unverified")
        rows.append({"id":d.get("id",descriptor.parent.name),
                     "sections":len(d.get("parts",[])),
                     "sourceParts":source,
                     "modelSHA256":sha(SHARED/d["runtimeModel"]) if
                      d.get("runtimeModel") and (SHARED/d["runtimeModel"]).is_file() else None,
                     "status":"PASS" if not blockers else "BLOCKED",
                     "blockers":sorted(set(blockers))})
    # Re-evaluate source geometry on every run; cached JSON is not proof.
    try:
        from tools.qa.audit_character_source_geometry import run as source_audit
        source_report=source_audit()
    except (OSError,ValueError,KeyError,IndexError,TypeError) as exc:
        source_report={"status":"ERROR","reason":str(exc),"assets":{}}
    for row in rows:
        refs=row["sourceParts"]
        asset_keys=[v for v in refs.values() if v in source_report.get("assets",{})]
        problems=[v for v in asset_keys if source_report["assets"][v]["status"]!="PASS"]
        if refs.get("hair")=="canonical_hair":
            if source_report.get("assets",{}).get("modern_bob",{}).get("status")!="PASS":
                problems.append("modern_bob")
        if problems or source_report.get("status")=="ERROR":
            row["blockers"]=sorted(set(row["blockers"]+["source_geometry_or_rig_audit_blocked"]))
            row["status"]="BLOCKED"
        row["sourceFidelityBlockers"]=sorted(set(problems))
    from collections import Counter
    hair_usage=Counter(x["sourceParts"].get("hair","unknown") for x in rows)
    head_usage=Counter(x["sourceParts"].get("head","unknown") for x in rows)
    return {"diversity":{"hairSources":dict(hair_usage),"headSources":dict(head_usage)},
            "schema":"northstar.characters.parity-audit.v1",
            "status":"PASS" if rows and all(x["status"]=="PASS" for x in rows) else "BLOCKED",
            "characters":rows,"count":len(rows)}
if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--output",type=Path,
                    default=ROOT/"out/qa/character_parity_audit.json")
    args=ap.parse_args()
    report=inspect()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n","utf8")
    print(json.dumps(report,indent=2,ensure_ascii=False))
