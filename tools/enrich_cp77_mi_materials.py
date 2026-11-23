#!/usr/bin/env python3
"""Resolve original external RED4 material instances available in installed archives.

External MI paths absent from the installed game are explicitly reported, never
substituted with unrelated YMAT maps. All source files remain private.
"""
from __future__ import annotations
import json
from collections import Counter
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.expand_cp77_material_textures import SELECT,alias,src_path
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SELECTION=PROJECT/"cp77_mi_selection.json"
MIRAW=PROJECT/"cp77_mi_raw"
REPORT=PROJECT/"cp77_mi_binding_manifest.json"

REDSLOTS={
    "BaseColor":"base_color","Diffuse":"base_color","Albedo":"base_color",
    "Normal":"normal","Roughness":"roughness","Metalness":"metallic",
    "Emissive":"emissive","EmissiveTexture":"emissive"}

def source_paths():
    selection=json.loads(SELECTION.read_text(encoding="utf-8"))
    bindings={}
    xbm=[]
    missing=[]
    for ref in selection["selected"]:
        f=MIRAW/Path(ref).with_suffix(".mi.json")
        if not f.is_file():
            missing.append(ref)
            continue
        doc=json.loads(f.read_text(encoding="utf-8"))["Data"]["RootChunk"]
        fields={}
        for entry in doc.get("values",[]):
            for name,kind in REDSLOTS.items():
                r=entry.get(name)
                path=src_path(r)
                if path and path.endswith(".xbm") and not any(
                    x in path.lower() for x in ("\\editor\\","\\placeholder\\")):
                    fields.setdefault(kind,path)
                    xbm.append(path)
        bindings[ref]={
            "texture_paths":fields,
            "source_base_material":src_path(doc.get("baseMaterial")),
            "source_mlsetup":next((
                src_path(e.get("MultilayerSetup")) for e in doc.get("values",[])
                if src_path(e.get("MultilayerSetup"))),None),
            "source_mlmask":next((
                src_path(e.get("MultilayerMask")) for e in doc.get("values",[])
                if src_path(e.get("MultilayerMask"))),None)
        }
    return selection,bindings,missing,list(dict.fromkeys(xbm))

def run():
    selection,decoded,missing,extra=source_paths()
    texplan=json.loads(SELECT.read_text(encoding="utf-8"))
    prior=set(texplan["selected"])
    additions=[x for x in extra if x not in prior]
    texplan["selected"].extend(additions)
    texplan["aliases"]={p:alias(p) for p in texplan["selected"]}
    texplan["source_mi_additional_xbm"]=additions
    SELECT.write_text(json.dumps(texplan,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    mapping={}
    for key,ref in selection["source_material_instance_refs"].items():
        if ref in decoded:mapping[key]=ref
    report={
        "schema":"northstar.cp77.external-material-instances.v1",
        "referenced_external_mi_paths":len(selection["selected"]),
        "decoded_original_mi":len(decoded),
        "unresolved_external_mi_paths":missing,
        "resolved_source_mesh_slots":len(mapping),
        "source_material_to_mi":mapping,
        "decoded_original_mi_materials":decoded,
        "new_original_xbm_selected":additions,
        "no_guessed_missing_mi_materials":True
    }
    REPORT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {k:report[k] for k in
        ("referenced_external_mi_paths","decoded_original_mi",
         "resolved_source_mesh_slots","new_original_xbm_selected")}

if __name__=="__main__":
    print(json.dumps(run(),ensure_ascii=False,indent=2))
