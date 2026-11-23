#!/usr/bin/env python3
"""Build exact REDengine multilayer dependency graph for the installed scene.

No guessed filenames, layer indices or material skins. Unresolved sources are
tracked and not converted to an unrelated texture. Game files stay private.
"""
from __future__ import annotations
from pathlib import Path
from collections import Counter
import json
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from tools.expand_cp77_material_textures import read_mesh,src_path

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUTPUT=PROJECT/"cp77_full_multilayer_selection.json"
SOURCE=PROJECT/"cp77_multilayer_raw"

def plan():
    scene=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
    material_slots={}
    setups=Counter()
    masks=Counter()
    templates=Counter()
    missing=Counter()
    source_instances=0
    from tools.dev.cp77_glb_parts_to_ydr import source_section_index
    for ref,asset in scene["assets"].items():
        doc=read_mesh(ref)
        if doc is None:missing["mesh_json_unavailable"]+=1;continue
        local=doc.get("localMaterialBuffer",{}).get("materials",[])
        entries={x.get("name",{}).get("$value"):x
                 for x in doc.get("materialEntries",[])}
        slots=asset["source_material_slots"]
        for j,section in enumerate(asset["original_sections"]):
            n=source_section_index(section["mesh_name"],j)
            if n>=len(slots):continue
            slot=slots[n]
            entry=entries.get(slot)
            if not entry or not entry.get("isLocalInstance"):continue
            index=int(entry.get("index",-1))
            if not 0<=index<len(local):continue
            material=local[index]
            setup=next((src_path(x.get("MultilayerSetup"))
                for x in material.get("values",[])
                if src_path(x.get("MultilayerSetup"))),None)
            mask=next((src_path(x.get("MultilayerMask"))
                for x in material.get("values",[])
                if src_path(x.get("MultilayerMask"))),None)
            if not setup:continue
            key=ref+"|"+slot
            if not mask:
                missing["mlsetup_without_mlmask"]+=1
                continue
            file=SOURCE/Path(setup).with_suffix(".mlsetup.json")
            if not file.exists():
                missing["mlsetup_json_missing"]+=1;continue
            d=json.loads(file.read_text(encoding="utf8"))["Data"]["RootChunk"]
            layers=d.get("layers",[])
            if not layers:missing["mlsetup_no_layers"]+=1;continue
            material_slots[key]={"setup":setup,"mask":mask,
                "layers":len(layers),"source_mesh":ref,"source_slot":slot}
            source_instances+=1
            setups[setup]+=1;masks[mask]+=1
            for layer in layers:
                reference=src_path(layer.get("material"))
                if reference:templates[reference]+=1
                else:missing["layer_template_missing"]+=1
    # Original CMaterialInstance may inherit an MLSetup/MLMask from an
    # external .mi. Those exact source dependencies were independently
    # decoded and verified from the installed RED4 archives.
    # Never infer a missing setup from a material slot's display name.
    mi_manifest=PROJECT/"cp77_mi_multilayer_source_slots.json"
    mi_added=0
    if mi_manifest.is_file():
        mi_slots=json.loads(mi_manifest.read_text(encoding="utf8"))["slots"]
        mi_bindings=json.loads((PROJECT/"cp77_mi_binding_manifest.json")
            .read_text(encoding="utf8"))["source_material_to_mi"]
        for key,source in sorted(mi_slots.items()):
            if key in material_slots:continue
            if mi_bindings.get(key)!=source["source_mi"]:
                raise ValueError("Unverified RED4 MI source binding: "+key)
            setup,mask=source["setup"],source["mask"]
            file=SOURCE/Path(setup).with_suffix(".mlsetup.json")
            manifest=PROJECT/"cp77_full_masks_export"/Path(mask).with_suffix(".masklist")
            if not file.is_file() or not manifest.is_file():
                missing["mi_source_dependency_not_exported"]+=1
                continue
            layers=json.loads(file.read_text(encoding="utf8"))[
                "Data"]["RootChunk"].get("layers",[])
            slices=[line.strip() for line in manifest.read_text(
                encoding="utf-8-sig").splitlines() if line.strip()]
            if not layers or len(slices)<len(layers):
                missing["mi_source_mask_incomplete"]+=1
                continue
            material_slots[key]={"setup":setup,"mask":mask,
                "layers":len(layers),"source_mesh":key.rsplit("|",1)[0],
                "source_slot":key.rsplit("|",1)[1],
                "source_mi":source["source_mi"]}
            source_instances+=1
            mi_added+=1
            setups[setup]+=1
            masks[mask]+=1
            for layer in layers:
                reference=src_path(layer.get("material"))
                if reference:templates[reference]+=1
                else:missing["mi_layer_template_missing"]+=1
    template_existing=sum((SOURCE/Path(x).with_suffix(".mltemplate.json")).is_file()
                          for x in templates)
    result={"schema":"northstar.cp77.full-multilayer-selection.v1",
        "material_source_slots":material_slots,
        "selected_setups":sorted(setups),
        "selected_masks":sorted(masks),
        "selected_templates":sorted(templates),
        "source_layer_template_usage":dict(templates),
        "setup_usage":dict(setups),
        "mask_usage":dict(masks),
        "unresolved":dict(missing),
        "scene_assets":len(scene["assets"]),
        "source_multilayer_material_slots":source_instances,
        "external_mi_multilayer_source_slots":mi_added,
        "existing_template_json":template_existing,
        "no_filename_inference":True}
    OUTPUT.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    return {"slots":source_instances,"mi_added":mi_added,
        "setups":len(setups),
        "masks":len(masks),"templates":len(templates),
        "templates_already_decoded":template_existing,
        "unresolved":dict(missing)}
if __name__=="__main__":
    print(json.dumps(plan(),indent=2,ensure_ascii=False))
