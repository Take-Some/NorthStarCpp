#!/usr/bin/env python3
"""Import original RED4 MLSetup -> MLTemplate + per-layer MLMask as native YMAT.

Every layer is sourced from exact .mesh->.mlsetup/.mlmask source references.
No guessed MI material families and no substitution for absent resources.
Microblend and RED4 proprietary parameter curves remain explicitly unresolved.
"""
from __future__ import annotations
from collections import Counter
from functools import lru_cache
from pathlib import Path
import hashlib
import json
import math
import xml.etree.ElementTree as ET

from tools.dev.pack_png_native_ytd import pack_ytd,longpath

PROJECT=Path(__file__).resolve().parents[2]/"Projects/CyberpunkRendererBenchmark"
SELECT=PROJECT/"cp77_full_multilayer_selection.json"
TEMPLATES=(PROJECT/"cp77_full_templates_raw",PROJECT/"cp77_multilayer_raw")
SETUPS=PROJECT/"cp77_multilayer_raw"
MASKS=PROJECT/"cp77_full_masks_export"
TARGET=PROJECT/"assets/textures"

def original_path(entry):
    if not isinstance(entry,dict):return ""
    d=entry.get("DepotPath",{})
    return d.get("$value","") if isinstance(d,dict) else ""

def find_original_template(ref):
    for folder in TEMPLATES:
        file=folder/Path(ref).with_suffix(".mltemplate.json")
        if file.is_file():return file
    return None

@lru_cache(maxsize=256)
def load_template(ref):
    file=find_original_template(ref)
    if file is None:raise ValueError("Missing source RED4 MLTemplate: "+ref)
    return json.loads(file.read_text(encoding="utf8"))["Data"]["RootChunk"]

@lru_cache(maxsize=256)
def load_setup(ref):
    file=SETUPS/Path(ref).with_suffix(".mlsetup.json")
    if not file.is_file():raise ValueError("Missing source RED4 MLSetup: "+ref)
    return json.loads(file.read_text(encoding="utf8"))["Data"]["RootChunk"]

def resolved_tint(layer,template):
    name=(layer.get("colorScale") or {}).get("$value","null")
    if name in ("","null","null_null"):
        return (1.,1.,1.,1.)
    values=[entry.get("v",{}).get("Elements") for entry in
            template.get("overrides",{}).get("colorScale",[])
            if entry.get("n",{}).get("$value")==name]
    if len(values)!=1 or not isinstance(values[0],list) or len(values[0])!=3:
        raise ValueError("Unresolved original RED4 colorScale="+name)
    floats=[float(x) for x in values[0]]
    if not all(math.isfinite(x) and 0<=x<=1 for x in floats):
        raise ValueError("Invalid RED4 authoring color scale")
    return (*floats,1.)

def source_layer(layer,texmap):
    template_ref=original_path(layer.get("material"))
    if not template_ref:return None,"layer_without_template"
    template=load_template(template_ref)
    mapping={}
    for source_key,slot in (
        ("colorTexture","base_color"),
        ("normalTexture","normal"),
        ("roughnessTexture","roughness"),
        ("metalnessTexture","metallic")):
        tex_ref=original_path(template.get(source_key))
        if tex_ref:
            native=texmap.get(tex_ref)
            if not native:
                return None,"missing_source_xbm:"+tex_ref
            mapping[slot]=native
    if "base_color" not in mapping:
        return None,"layer_without_original_base_color"
    tint=resolved_tint(layer,template)
    tiled=float(layer.get("matTile",1))*float(template.get("tilingMultiplier",1))
    if not (math.isfinite(tiled) and 0.001<=abs(tiled)<=4096):
        return None,"invalid_uv_tiling"
    opacity=float(layer.get("opacity",1))
    if not (math.isfinite(opacity) and 0<=opacity<=1):
        return None,"invalid_opacity"
    off_u=float(layer.get("offsetU",0))
    off_v=float(layer.get("offsetV",0))
    if not (math.isfinite(off_u) and abs(off_u)<=4096 and
            math.isfinite(off_v) and abs(off_v)<=4096):
        return None,"invalid_uv_offset"
    # Exact original MLTemplate PBR maps + authored override tint.
    # RED4 microblend/roughness remap shader fields are tracked separately.
    return {
        "blend":"mix","opacity":opacity,
        "base_color":tint,"roughness":1. if "roughness" in mapping else .65,
        "metallic":1. if "metallic" in mapping else 0.,
        "scale_u":tiled,"scale_v":tiled,"offset_u":off_u,"offset_v":off_v,
        "maps":mapping,
        "source_template":template_ref,
        "unimplemented_microblend":original_path(layer.get("microblend")),
        "source_roughLevelsIn":(layer.get("roughLevelsIn") or {}).get("$value"),
        "source_roughLevelsOut":(layer.get("roughLevelsOut") or {}).get("$value")
    },None

def mask_files(ref):
    manifest=MASKS/Path(ref).with_suffix(".masklist")
    if not manifest.is_file():
        raise ValueError("Missing exported original RED4 masklist")
    lines=manifest.read_text(encoding="utf-8-sig").splitlines()
    files=[manifest.parent/Path(line.strip()) for line in lines if line.strip()]
    for file in files:
        with open(longpath(file),"rb") as source:
            if source.read(8)!=bytes((137,80,78,71,13,10,26,10)):
                raise ValueError("Invalid original RED4 exported mask PNG")
    return files

def prepare_native_stacks(project,texmap,materials):
    plan=json.loads(SELECT.read_text(encoding="utf8"))
    stats=Counter()
    reason_by_key={}
    surplus_masks_by_key={}
    selected={}
    mask_specs={}
    for key,source in sorted(plan["material_source_slots"].items()):
        try:
            setup=load_setup(source["setup"])
            layers=setup["layers"]
            mask=mask_files(source["mask"])
            if not layers or len(mask)<len(layers):
                stats["unmatched_mask_layers"]+=1
                reason_by_key[key]="Original MLMask contains fewer layers than MLSetup"
                continue
            # A shared RED4 mask can contain extra slices for other setup
            # variants. Never guess indices: all authored layers still map
            # to their original slices [0, layer_count); extras remain unused.
            if len(mask)>len(layers):
                stats["source_mask_surplus_slots"]+=1
                surplus_masks_by_key[key]={
                    "setup_layers":len(layers),"source_mask_layers":len(mask),
                    "policy":"exact_indexed_prefix; extra slices unused"}
            stack=[]
            for i,entry in enumerate(layers):
                mapped,reason=source_layer(entry,texmap)
                if mapped is None:
                    reason_by_key[key]=reason
                    stats["unresolved_layer_source"]+=1
                    break
                mapped["id"]=f"layer_{i:02d}"
                mapped["source_mask_index"]=i
                stack.append(mapped)
            else:
                selected[key]={"layers":stack,
                    "mask":source["mask"],"setup":source["setup"]}
                mask_specs[source["mask"]]=mask
                stats["exact_source_multilayer_slots"]+=1
        except (ValueError,KeyError,OSError) as error:
            stats["unavailable_source_material"]+=1
            reason_by_key[key]=str(error)[:160]
    # Pack exact original per-layer mask PNGs, never resize or fabricate.
    TARGET.mkdir(parents=True,exist_ok=True)
    previous_report_path=PROJECT/"cp77_full_multilayer_binding_manifest.json"
    previous_masks=(json.loads(previous_report_path.read_text(encoding="utf8"))
        .get("masks",{}) if previous_report_path.is_file() else {})
    native_mask_map={}
    for index,(ref,files) in enumerate(sorted(mask_specs.items())):
        h=hashlib.sha1(ref.encode("utf8")).hexdigest()[:12]
        name=f"cp77_mlmask_{h}.ytd"
        dest=TARGET/name
        sources=[(f"mask_{i:02d}",file,True) for i,file in enumerate(files)]
        prev=previous_masks.get(ref,{})
        eligible=(dest.is_file() and prev.get("layers")==len(files)
            and prev.get("dictionary")=="textures/"+name)
        if eligible:
            try:
                import os
                mtime=os.stat(longpath(dest)).st_mtime_ns
                eligible=all(os.stat(longpath(file)).st_mtime_ns<=mtime
                             for file in files)
                if eligible:
                    with open(longpath(dest),"rb") as inp:
                        data=inp.read()
                    eligible=hashlib.sha256(data).hexdigest()==prev.get("sha256")
                    if eligible:
                        from tools.dev.verify_cp77_benchmark_materials import texture_names
                        eligible=texture_names(dest)=={
                            f"mask_{i:02d}" for i in range(len(files))}
            except (OSError,ValueError):
                eligible=False
        if not eligible:
            data=pack_ytd(sources)
            dest.write_bytes(data)
        native_mask_map[ref]={
            "dictionary":"textures/"+name,
            "layers":len(files),"bytes":len(data),
            "sha256":hashlib.sha256(data).hexdigest()}
    for key,source in selected.items():
        if key not in materials:
            mesh,slot=key.rsplit("|",1)
            name="red_"+hashlib.sha1(key.encode()).hexdigest()[:16]
            materials[key]={"material":name,"maps":{},
                "source_ref":mesh,"source_slot":slot}
        shared_key=(source["setup"].casefold()+"|"+source["mask"].casefold())
        materials[key]["material"]="red_ml_"+hashlib.sha1(
            shared_key.encode("utf8")).hexdigest()[:20]
        materials[key]["maps"]={}
        materials[key]["source_full_multilayer"]=source["setup"]
        materials[key]["source_mlmask"]=source["mask"]
        for i,layer in enumerate(source["layers"]):
            layer["mask_ref"]=(native_mask_map[source["mask"]]["dictionary"]
                                +f"@mask_{i:02d}")
    report={
        "schema":"northstar.cp77.full-native-multilayer.v1",
        "source_material_slots":len(plan["material_source_slots"]),
        "compiled_material_stacks":len(selected),
        "packed_source_mlmasks":len(native_mask_map),
        "packed_source_mask_layers":sum(x["layers"] for x in native_mask_map.values()),
        "original_MLTemplate_pbr_maps":True,
        "original_MLSetup_tint_tiling_opacity":True,
        "original_MLMask_layer_pixels":True,
        "RED4_microblend_curves_and_shader_parity":False,
        "unresolved_slots":reason_by_key,
        "source_masks_with_unused_extra_layers":surplus_masks_by_key,
        "stats":dict(stats),
        "masks":native_mask_map,
        "shader_semantics":"Original RED4 masks/templates are linked; NorthStar provider-neutral composition uses authored mix and source overrides; proprietary RED4 microblends and mask remapping require further work.",
    }
    (PROJECT/"cp77_full_multilayer_binding_manifest.json").write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return selected,report

def append_native_layers(parent,original):
    layers=ET.SubElement(parent,"Layers")
    for l in original["layers"]:
        attrs={
            "id":l["id"],"blend":l["blend"],"mask":l["mask_ref"],
            "mask_channel":"r","opacity":format(l["opacity"],".8g"),
            "scale_u":format(l["scale_u"],".8g"),
            "scale_v":format(l["scale_v"],".8g"),
            "offset_u":format(l["offset_u"],".8g"),
            "offset_v":format(l["offset_v"],".8g"),
            "roughness":format(l["roughness"],".8g"),
            "metallic":format(l["metallic"],".8g"),
            "base_color":",".join(format(x,".8g") for x in l["base_color"]),
        }
        layer=ET.SubElement(layers,"Layer",**attrs)
        texture_node=ET.SubElement(layer,"Textures")
        for slot,ref in sorted(l["maps"].items()):
            ET.SubElement(texture_node,"Texture",slot=slot,ref=ref)
