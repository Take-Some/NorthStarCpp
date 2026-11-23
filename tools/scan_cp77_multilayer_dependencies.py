#!/usr/bin/env python3
"""Scan original RED4 .mesh -> .mlsetup -> .mltemplate -> .xbm dependencies.

Uses *only* the installed game's locally extracted resources. The first
MLSetup layer gives an approximation, not a replacement for RED4 MLMask
weights/microblend operations. The manifest tracks this distinction.
"""
from __future__ import annotations
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
import tools.create_cp77_official_benchmark as official
from tools.expand_cp77_material_textures import role,read_mesh
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RAW=PROJECT/"cp77_multilayer_raw"
SETUPS=PROJECT/"cp77_mlsetup_selection.json"
TEMPLATES=PROJECT/"cp77_mltemplate_selection.json"
MAPS=PROJECT/"cp77_multilayer_binding_manifest.json"

def entry_mi(ref,slot):
    doc=read_mesh(ref)
    if not doc:return {}
    entries={x.get("name",{}).get("$value"):x for x in doc.get("materialEntries",[])}
    e=entries.get(slot)
    mats=doc.get("localMaterialBuffer",{}).get("materials",[])
    if not e or not e.get("isLocalInstance"):return {}
    i=int(e.get("index",-1))
    return mats[i] if 0<=i<len(mats) else {}

def dependencies():
    manifest=json.loads((PROJECT/"official_benchmark_manifest.json").read_text())
    found={}
    frequency=Counter()
    for ref,mesh in manifest["assets"].items():
        slots=mesh.get("source_material_slots",[])
        for part in mesh.get("original_sections",[]):
            m=re.search(r"submesh_(\d+)",part["mesh_name"],re.I)
            i=int(m.group(1)) if m else 0
            if i>=len(slots):continue
            slot=slots[i]
            raw=entry_mi(ref,slot)
            for value in raw.get("values",[]):
                p=value.get("MultilayerSetup",{}).get("DepotPath",{}).get("$value","")
                if isinstance(p,str) and p.endswith(".mlsetup"):
                    frequency[p]+=1
                    found[ref+"|"+slot]=p
    return found,frequency

def plan_setups():
    bindings,count=dependencies()
    chosen=sorted(count,key=lambda x:(-count[x],x))
    result={"schema":"northstar.cp77.mlsetup-selection.v1",
            "selected":chosen,"frequency":dict(count),
            "submesh_setup_bindings":bindings}
    SETUPS.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {"submesh_bindings":len(bindings),"mlsetup_count":len(chosen)}

def reference(ref):
    return RAW/Path(ref).with_suffix(Path(ref).suffix+".json")

def plan_templates():
    if not SETUPS.is_file():plan_setups()
    data=json.loads(SETUPS.read_text())
    setups={}
    count=Counter()
    for setup in data["selected"]:
        p=reference(setup)
        if not p.is_file():continue
        d=json.loads(p.read_text())["Data"]["RootChunk"]
        layers=d.get("layers",[])
        for layer in layers:
            ref=layer.get("material",{}).get("DepotPath",{}).get("$value","")
            if isinstance(ref,str) and ref.endswith(".mltemplate"):
                count[ref]+=1
        # Explicitly preview ONLY layer 0. It is often a substrate and can
        # differ significantly from the final MLMask composite.
        top=layers[0].get("material",{}).get("DepotPath",{}).get("$value","") if layers else ""
        if isinstance(top,str) and top.endswith(".mltemplate"):setups[setup]=top
    selected=sorted(set(setups.values()))
    TEMPLATES.write_text(json.dumps({
        "schema":"northstar.cp77.mltemplate-selection.v1",
        "selected":selected,"mlsetup_primary_template":setups,
        "layer_count_multilayer_not_reconstructed":True,
        "unmatched_setups":[s for s in data["selected"] if s not in setups]
    },ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {"extracted_mlsetups":len(setups),"primary_mltemplates":len(selected),
            "total_referenced_mltemplates":len(count)}

def plan_maps():
    if not TEMPLATES.is_file():plan_templates()
    templates=json.loads(TEMPLATES.read_text())
    setups=json.loads(SETUPS.read_text())
    template_maps={}
    tex_count=Counter()
    for template in templates["selected"]:
        p=reference(template)
        if not p.is_file():continue
        data=json.loads(p.read_text())["Data"]["RootChunk"]
        mapping={}
        for key,slot in (("colorTexture","base_color"),("normalTexture","normal"),
                         ("roughnessTexture","roughness")):
            r=data.get(key,{}).get("DepotPath",{}).get("$value","")
            if isinstance(r,str) and r.endswith(".xbm") and not any(
                token in r.lower() for token in ("\\default\\black","\\default\\white","\\editor\\")):
                mapping[slot]=r
                tex_count[r]+=1
        if mapping:template_maps[template]=mapping
    from tools.expand_cp77_material_textures import SELECT, alias
    direct=json.loads(SELECT.read_text())
    original=list(direct["selected"])
    # Prefer actual colour maps, then normal and roughness when the source
    # template is shared by many benchmark meshes. Keep a bounded GPU set.
    ordered=sorted(tex_count,key=lambda p:(
        {"base_color":0,"normal":1,"roughness":2}.get(role(p),3),
        -tex_count[p],p))
    added=[p for p in ordered if p not in original][:80]
    direct["selected"]=original+added
    direct["aliases"]={p:alias(p) for p in direct["selected"]}
    direct["multilayer_extra_selected"]=len(added)
    SELECT.write_text(json.dumps(direct,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    bindings={}
    for key,setup in setups["submesh_setup_bindings"].items():
        template=templates["mlsetup_primary_template"].get(setup)
        mapped=template_maps.get(template,{})
        if mapped:bindings[key]={"source_mlsetup":setup,"source_template":template,"maps":mapped}
    MAPS.write_text(json.dumps({
        "schema":"northstar.cp77.mltemplate-preview-bindings.v1",
        "bindings":bindings,
        "original_layer_blend_reconstructed":False,
        "source_mlsolved":len(setups["submesh_setup_bindings"]),
        "primary_layer_xbm_dependencies":len(tex_count),
        "selected_new_xbm":len(added)
    },ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {"template_resources":len(template_maps),
            "submesh_layer0_bindings":len(bindings),
            "additional_xbm_selected":len(added),
            "total_texture_plan":len(direct["selected"])}

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--stage",choices=["setups","templates","maps"],required=True)
    args=p.parse_args()
    run={"setups":plan_setups,"templates":plan_templates,"maps":plan_maps}[args.stage]
    print(json.dumps(run(),ensure_ascii=False,indent=2))
