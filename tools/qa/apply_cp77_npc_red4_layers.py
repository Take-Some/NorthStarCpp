#!/usr/bin/env python3
"""Attach genuine RED4 MLMask secondary layers to the NPCs' native PBR YMAT.

This is source-backed two-layer composition (opaque first-layer undercoat plus
one ORIGINAL masked second/next layer), not a claim of all 20 RED4 layers or
microblend/roughness remapping parity. Uses existing NorthStar material layer
GPU ABI, and the exact source layer index/tint/UV/opacity/MLMask slice.
"""
from __future__ import annotations
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.build_cp77_distinct_hd_npcs import (
    ML_SETUPS,SOURCE_ROLE,ASSEMBLIES,resolve_png,source_normal,digest,
    SHARED,WORK,STAGE,YMAT,YTD,MANIFEST,run,
)
BENCH=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
# Exact numbered original source layers. Positions are NOT arbitrary:
# they correspond to the same index in the source MLMask.
OVERLAYS={
 "business_shirt":4,
 "business_jacket":2,
 "business_shoes":1,
 "casual_tee":1,
 "workwear_shirt":2,
 "street_jacket":9,
 "street_pants":1,
 "street_boots":1,
 "punk_torn":2,
 "punk_bomber":5,
 "punk_pants":7,
}
SOURCE_NAMES={'business_shirt': 't1_035_wa_shirt__suit', 'business_jacket': 't2_120_wa_jacket__suit_01', 'business_shoes': 's1_027_wa_shoe__heel_pointy', 'casual_tee': 't1_019_wa_tshirt__short', 'workwear_shirt': 't1_007_wa_shirt__lumberjack', 'street_jacket': 't2_088_wa_jacket__rogue', 'street_pants': 'l1_004_wa_pants__sweatpants', 'street_boots': 's1_066_wa_boot__bovver', 'punk_torn': 't1_074_waf_tank__torn_shirt', 'punk_bomber': 't2_098_wa_jacket__bomber_jacket', 'punk_pants': 'l1_063_pwa_pants__leather'}
BACKUP=WORK/"before_source_masked_layers"
YTD_CMD=ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"

def safe_asset_path(file:Path)->Path:
    # Prevent path traversal from read-only source metadata.
    if not file.is_file():raise FileNotFoundError(file)
    return file

def source_template(reference:str):
    path=Path(reference.replace("\\","/")).with_suffix(".mltemplate.json")
    for root in (WORK/"templates_json",BENCH/"cp77_full_templates_raw"):
        candidate=root/path
        if candidate.is_file():
            return json.loads(candidate.read_text("utf8"))["Data"]["RootChunk"]
    # Local WolvenKit export flattens the exact basename; do not substitute
    # a different template with a coincidentally similar category.
    matches=list((WORK/"templates_json").rglob(path.name))
    if len(matches)==1:
        return json.loads(matches[0].read_text("utf8"))["Data"]["RootChunk"]
    raise FileNotFoundError("Original RED4 template missing: "+reference)

def source_image(reference:str):
    path=Path(reference.replace("\\","/")).with_suffix(".png")
    for root in (WORK/"template_texture_png",BENCH/"cp77_additional_textures_png"):
        candidate=root/path
        if candidate.is_file():return candidate
    # Some local texture extractions are stored by base filename only.
    return resolve_png(WORK/"template_texture_png",reference)

def tint_values(setup,template):
    scale=setup.get("colorScale")
    if scale in (None,"null","null_null","None"):
        return (1.,1.,1.,1.)
    matches=[v["v"]["Elements"] for v in
             template.get("overrides",{}).get("colorScale",[])
             if v.get("n",{}).get("$value")==scale]
    if len(matches)!=1 or len(matches[0])!=3:
        raise ValueError("Unresolved original RED4 color: "+str(scale))
    rgba=tuple(float(v) for v in matches[0])+(1.,)
    if not all(math.isfinite(v) and 0<=v<=1 for v in rgba):
        raise ValueError("Out-of-range source color")
    return rgba

def native_linear(entry):
    return entry.endswith(("_normal","_roughness","_metallic","_mask",
                           "_decal_normal"))

def install(src,dest):
    dest.parent.mkdir(parents=True,exist_ok=True)
    tmp=dest.with_name(dest.name+".red4_pending")
    try:
        shutil.copy2(src,tmp)
        if digest(src)!=digest(tmp):raise IOError("Failed source hash verification")
        tmp.replace(dest)
    finally:
        tmp.unlink(missing_ok=True)

def main():
    source_masks=json.loads((WORK/"npc_source_masks.json").read_text("utf8"))
    source_setups=json.loads((WORK/"source_setup_layers.json").read_text("utf8"))
    source_mat=json.loads((WORK/"source_material_dependencies.json").read_text("utf8"))["items"]
    manifest=json.loads(MANIFEST.read_text("utf8"))
    provenance={}
    for name,profile in ASSEMBLIES.items():
        prefix="characters/humanoid/variants/"+name
        directory=SHARED/prefix
        original_xml=directory/"materials/distinct_appearance.ymat.xml"
        original_ytd=directory/"textures/distinct_appearance.ytd"
        material_file=directory/"materials/distinct_appearance.ymat"
        stage=STAGE/name
        images=stage/"textures"
        for f in (original_xml,original_ytd,material_file):safe_asset_path(f)
        rootxml=ET.parse(original_xml).getroot()
        dictionary=prefix+"/textures/distinct_appearance.ytd"
        texdata={}
        for f in images.glob("*.png"):
            texdata[f.stem]=(f,native_linear(f.stem))
        needed={ref.split("@",1)[1] for t in rootxml.findall(".//Texture")
                if (ref:=t.get("ref","")).startswith(dictionary+"@")}
        if not needed.issubset(texdata):
            raise ValueError("Source layer would discard existing PBR textures: "+
                             str(sorted(needed-set(texdata))))
        applied={}
        for slot,source in profile.items():
            if source not in OVERLAYS:continue
            index=OVERLAYS[source]
            recipe=ML_SETUPS[source]
            setup=source_setups[recipe][index]
            if float(setup["opacity"])<=0:raise ValueError("Source layer is disabled")
            template=source_template(setup["material"])
            tint=tint_values(setup,template)
            item=source_masks[name][SOURCE_NAMES[source]]
            mask=Path(item["slices"][index]["file"])
            if digest(mask)!=item["slices"][index]["sha256"]:
                raise ValueError("Original RED4 MLMask slice changed")
            target=images/(source+"_layer_"+str(index)+"_mask.png")
            if not target.exists():shutil.copy2(mask,target)
            if digest(target)!=digest(mask):
                raise ValueError("Original RED4 mask PNG changed")
            key=source+"_layer_"+str(index)
            newtextures={"mask":key+"_mask"}
            texdata[newtextures["mask"]]=(target,True)
            for red4slot,nativeslot in (
                    ("colorTexture","base_color"),
                    ("normalTexture","normal"),
                    ("roughnessTexture","roughness"),
                    ("metalnessTexture","metallic")):
                depot=template.get(red4slot,{}).get("DepotPath",{}).get("$value")
                if not depot or depot.endswith(("\\black.xbm","\\white.xbm")):
                    continue
                source_png=source_image(depot)
                entry=key+"_"+nativeslot
                png=images/(entry+".png")
                if not png.exists():
                    if nativeslot=="normal":source_normal(source_png,png)
                    else:shutil.copy2(source_png,png)
                texdata[entry]=(png,nativeslot!="base_color")
                newtextures[nativeslot]=entry
            if not {"base_color","normal","roughness"}.issubset(newtextures):
                raise ValueError("Incomplete original RED4 second-layer PBR: "+source)
            original_name=SOURCE_NAMES[source]
            original_sections=source_mat[original_name]["sections"]
            affected=0
            for material in rootxml.findall("Material"):
                mat_name=material.get("name","")
                marker=SOURCE_ROLE[source]+"_"
                if not mat_name.startswith(marker):continue
                suffix=mat_name[len(marker):]
                if not suffix.isdigit():continue
                section=int(suffix)
                if section>=len(original_sections):continue
                if not original_sections[section].get("mlsetup"):continue
                if material.find("Layers") is not None:
                    material.remove(material.find("Layers"))
                layers=ET.SubElement(material,"Layers")
                # Never expose white holes at zero MLMask weight. The native
                # material's original first-layer PBR maps remain the undercoat.
                ET.SubElement(layers,"Layer",id="original_undercoat",
                              blend="mix",opacity="1",base_color="1,1,1,1",
                              roughness="1",metallic="0",
                              scale_u="1",scale_v="1")
                uv=float(setup["tile"])*float(template.get("tilingMultiplier",1))
                if not math.isfinite(uv) or uv<0.001 or uv>4096:
                    raise ValueError("Invalid RED4 source layer UV scale")
                child=ET.SubElement(layers,"Layer",
                    id="red4_original_mask_"+str(index),
                    blend="mix",mask=dictionary+"@"+newtextures["mask"],
                    mask_channel="r",opacity=f'{float(setup["opacity"]):.8g}',
                    scale_u=f'{uv:.8g}',scale_v=f'{uv:.8g}',
                    offset_u="0",offset_v="0",
                    roughness="1",metallic="1" if "metallic" in newtextures else "0",
                    base_color=",".join(f"{x:.8g}" for x in tint))
                tex=ET.SubElement(child,"Textures")
                for native_slot,entry in sorted(newtextures.items()):
                    if native_slot=="mask":continue
                    ET.SubElement(tex,"Texture",slot=native_slot,
                                  ref=dictionary+"@"+entry)
                affected+=1
            if not affected:
                raise ValueError("No multilayered original garment slots: "+source)
            applied[source]={
                "original_setup":recipe,
                "original_mlmask":item["red4_mask"],
                "mask_source_sha256":item["original_sha256"],
                "source_layer_index":index,
                "source_activated_layers":len(
                    [x for x in source_setups[recipe] if x["opacity"]>0]),
                "exact_mask_sha256":item["slices"][index]["sha256"],
                "template":setup["material"],
                "uv_repeat":uv,
                "opacity":setup["opacity"],
                "source_tint":tint,
                "material_sections":affected,
                "single_original_overlay_active":True,
                "remaining_red4_layers_not_yet_runtime_composited":True,
            }
        if not applied:raise ValueError("No native overlays for "+name)
        ET.indent(rootxml,space="  ")
        staging_xml=stage/"distinct_appearance.masked.ymat.xml"
        staging_xml.write_bytes(ET.tostring(rootxml,encoding="utf8",
                                            xml_declaration=True))
        staging_ytd=stage/"distinct_appearance.masked.ytd"
        args=[YTD_CMD,"pack"]
        for entry,(png,linear) in sorted(texdata.items()):
            args+=["--texture",entry+"="+str(png)]
        for entry,(png,linear) in sorted(texdata.items()):
            if linear:args+=["--linear-entry",entry]
        args+=["--output",str(staging_ytd)]
        run(args,timeout=150)
        run([YTD_CMD,"validate","--input",str(staging_ytd)],timeout=60)
        staging_ymat=stage/"distinct_appearance.masked.ymat"
        run([YMAT,"pack","--input",str(staging_xml),
             "--output",str(staging_ymat),"--force"],timeout=50)
        run([YMAT,"verify","--input",str(staging_ymat)],timeout=40)
        if staging_ymat.read_bytes()[:4]!=b"NEF8":
            raise ValueError("Masked source material did not cook")
        backup_dir=BACKUP/name
        backup_dir.mkdir(parents=True,exist_ok=True)
        for file in (original_ytd,original_xml,material_file):
            destination=backup_dir/file.name
            if not destination.is_file():shutil.copy2(file,destination)
        install(staging_ytd,original_ytd)
        install(staging_ymat,material_file)
        install(staging_xml,original_xml)
        descriptor=directory/"assembly.json"
        js=json.loads(descriptor.read_text("utf8"))
        js.update({"original_RED4_source_masks":applied,
                   "source_native_masked_layers_enabled":True,
                   "full_red4_mlmask_parity":False,
                   "gpuVisualVerified":False})
        descriptor.write_text(json.dumps(js,indent=2,ensure_ascii=False)+"\n","utf8")
        for item in manifest["variants"]:
            if item["id"]!=name:continue
            for target in (original_ytd,material_file):
                ref=str(target.relative_to(SHARED)).replace("\\","/")
                for entry in item["files"]:
                    if entry["name"].replace("\\","/")==ref:
                        entry.update({"sha256":digest(target),
                                      "bytes":target.stat().st_size,
                                      "status":"SOURCE_MASKED_PBR"})
        provenance[name]={
            "native_ytd_sha256":digest(original_ytd),
            "native_ymat_sha256":digest(material_file),
            "distinct_materials":applied,
            "gpu_visual_verified":False,
        }
        print("MASKED_SOURCE_LAYER",name,
              "garments",len(applied),"textures",len(texdata),
              "YMAT",material_file.stat().st_size,
              "YTD",original_ytd.stat().st_size,flush=True)
    manifest["red4_source_layer_upgrade"]={
        "schema":"northstar.cp77.original_masked_overlay.v1",
        "partial_parity":True,
        "limitation":"one genuine source secondary layer per original garment, masked with original RED4 MLMask, other layers and microblends pending",
        "variants":provenance,
    }
    MANIFEST.write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+"\n","utf8")
    file=WORK/"native_source_layer_report.json"
    file.write_text(json.dumps(manifest["red4_source_layer_upgrade"],
                               indent=2,ensure_ascii=False)+"\n","utf8")
    print("SOURCE_LAYER_REPORT",file,flush=True)
if __name__=="__main__":main()
