#!/usr/bin/env python3
"""Import authentic alternate RED4 UpperBody garments for NorthStar's public slots.

Native YDD/YMT uses the existing 71-joint bind pose and 8-weight source
skinning. The YMAT/YTD keep each garment's original MLSetup first-layer
fabric PBR/normal textures, tint and UV repeat. Source RED4 MLMask microblends
are deliberately not claimed as complete. Original game files are read-only.
"""
from pathlib import Path
import copy
import hashlib
import json
import math
import os
import shutil
import sys
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import build_female_urban_hd as hd
from tools.qa.build_native_female_character import read_glb
from tools.qa.build_cp77_distinct_hd_npcs import (
 SHARED,WORK,STAGE,YMAT,MAGICK,resolve_png,source_normal,tile,run,digest,install
)
from tools.qa.build_cp77_accessory_sets import canonical_template,colorscale

from tools.qa.character_garment_fit import FITS, exposed_skin, visible_inner_shirt, coverage_report
YTD=ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
BENCH=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
CONFIG={
 "formal_vest":("vest_formal","t1_102_wa_shirt__vest","ml_t1_102_ma_shirt__vest"),
 "lab_shirt":("shirt_scientist","t1_094_wa_shirt__scientist","ml_t1_094_wa_shirt__scientist"),
 "misty_blouse":("shirt_misty","t1_084_wa_shirt__misty","ml_misty_shirt"),
 "casual_tank":("top_casual","t1_082_wa_tank__casual","ml_t1_082_wa_tank__casual"),
}
def template_library():
    entries={}
    for base in [WORK/"templates_json",BENCH/"cp77_full_templates_raw"]:
        for f in base.rglob("*.mltemplate.json"):
            if f.name not in entries:
                entries[f.name]=json.loads(f.read_text("utf8"))["Data"]["RootChunk"]
    return entries
def garment_source_img(ref):
    expected=Path(ref.replace("\\","/")).with_suffix(".png")
    for base in (WORK/"template_texture_png",BENCH/"cp77_additional_textures_png"):
        f=base/expected
        if f.is_file():return f
    return resolve_png(WORK/"template_texture_png",ref)
def write_out():
    inv=json.loads((WORK/"source_inventory.json").read_text("utf8"))["source_items"]
    metas=json.loads((WORK/"source_material_dependencies.json").read_text("utf8"))["items"]
    recipes=json.loads((WORK/"source_setup_layers.json").read_text("utf8"))
    templates=template_library()
    _,native,world=hd.target_skeleton()
    common="characters/humanoid/variants/female_urban_01/textures/hd_appearance.ytd"
    old=(hd.PREFIX,hd.MATERIAL_BASE)
    results={}
    # Use the actual RED4 female body HQL, not the legacy YDD segments
    # accidentally tagged as jacket/pants materials. This source supplies
    # original skin UVs, 8-weight streams, shoulders, belly and forearms.
    body_entry=inv["female_average_body_hql"]["glb"]
    if len(body_entry)!=1:raise ValueError("Missing unique RED4 female body HQL")
    body_path=Path(body_entry[0]["path"])
    if digest(body_path)!=body_entry[0]["sha256"]:
        raise ValueError("Original RED4 body source hash mismatch")
    body_gltf,_=read_glb(body_path)
    roles=("skin_chest","neck","skin_stomach","skin_hips",
        "skin_thighs","skin_calves","skin_shins","skin_feet",
        "skin_shoulders","skin_forearms","hands")
    if len(body_gltf.get("meshes",[]))!=len(roles):
        raise ValueError("Source RED4 body submesh layout changed")
    original_body=hd.read_source_glb(body_path,roles,native,world)
    for i,part in enumerate(original_body):
        part.slot=("neck" if i==1 else "hands" if i==10 else "skin_body")
        part.notes["sourceOriginalRED4BodyHql"]=body_entry[0]["sha256"]
    exposed_base=[original_body[1],original_body[10]]
    # Full original RED4 business shirt fills the volume below outer garments.
    # The cropped neon sweater was NOT an appropriate underlayer: visual D3D12
    # frames showed bright incorrect fabrics and exposed torso/UV seams.
    shirt_file=Path(inv["business_shirt"]["glb"][0]["path"])
    inner_shirt=hd.read_source_glb(
        shirt_file,("shirt_inner_business",),native,world)
    try:
        for style,(tag,original,setup_key) in CONFIG.items():
            record=inv[tag]["glb"]
            if len(record)!=1:raise FileNotFoundError("Source not uniquely extracted "+tag)
            f=Path(record[0]["path"])
            if digest(f)!=record[0]["sha256"]:
                raise ValueError("Original garment modified in staging")
            gltf,_=read_glb(f)
            names=tuple("shirt_"+style+"_"+str(i) for i in range(len(gltf["meshes"])))
            garments=hd.read_source_glb(f,names,native,world)
            prefix="characters/garments/"+style
            hd.PREFIX=prefix;hd.MATERIAL_BASE=prefix+"/materials/appearance.ymat@"
            # Bake explicit original-body visibility at import time. Retain
            # exposed waist/shoulder skin; do not draw body behind opaque tops.
            anatomy=[copy.deepcopy(part) for part in exposed_base]
            exposed=exposed_skin(style,original_body)
            inner=[]
            if FITS[style]["inner"]=="business_shirt":
                inner=[visible_inner_shirt(copy.deepcopy(inner_shirt[0]))]
            selected=anatomy+exposed+inner+garments
            coverage=coverage_report(style,exposed,inner)
            binary,parts=hd.pack(selected,style)
            if binary[:4]!=b"NEF8":raise ValueError("Failed NEF8 garment")
            work=STAGE/"garments"/style
            texroot=work/"textures"
            texroot.mkdir(parents=True,exist_ok=True)
            model=work/(style+".ydd")
            model.write_bytes(binary)
            source_sections=metas[original]["sections"]
            if len(source_sections)<len(garments):
                raise ValueError("Missing original material groups "+style)
            layer=recipes[setup_key][0]
            tmpl=canonical_template(layer["material"],templates)
            tint=colorscale(layer,tmpl)
            textures={}
            exact_normal=next((x["normal"] for x in source_sections
                              if x.get("normal")),None)
            if not exact_normal:raise FileNotFoundError("Missing source normal "+style)
            for field,channel,linear in [
                ("colorTexture","albedo",False),
                ("roughnessTexture","roughness",True),
                ("metalnessTexture","metallic",True)]:
                dep=tmpl.get(field,{}).get("DepotPath",{}).get("$value")
                if not dep or dep.lower().endswith(("\\black.xbm","\\white.xbm")):
                    continue
                png=garment_source_img(dep)
                target=texroot/(channel+".png")
                tile(png,target,1536,float(layer["tile"]),
                     tint if channel=="albedo" else None)
                textures[channel]=(target,linear)
            norm=texroot/"normal.png"
            source_normal(resolve_png(WORK/"dependencies_textures_raw",exact_normal),norm)
            textures["normal"]=(norm,True)
            if not {"albedo","roughness","normal"}.issubset(textures):
                raise ValueError("Incomplete real PBR garment layer "+style)
            detail={}
            for index,m in enumerate(garments):
                source_meta=source_sections[index]
                if source_meta["mlsetup"]:continue
                imgs=source_meta["images"]
                alb=next((r for r in imgs if "garment_decals_d0" in r.lower()),None)
                normal=next((r for r in imgs if "garment_decals_n0" in r.lower()),None)
                if not alb or not normal:
                    # Missing source image cannot be substituted with a random
                    # diffuse texture. Reject the unverified garment instead.
                    raise ValueError("Unsupported real decal material "+style+" "+str(index))
                key=m.slot
                img=texroot/(key+"_albedo.png")
                if not img.is_file():
                    shutil.copy2(resolve_png(WORK/"dependencies_textures_raw",alb),img)
                texnorm=texroot/(key+"_normal.png")
                source_normal(resolve_png(WORK/"dependencies_textures_raw",normal),texnorm)
                textures[key+"_albedo"]=(img,False)
                textures[key+"_normal"]=(texnorm,True)
                detail[key]={"albedo":key+"_albedo","normal":key+"_normal",
                             "source_material":source_meta["source_material"]}
            ytd=work/"appearance.ytd"
            cmd=[YTD,"pack"]
            for name,(img,linear) in sorted(textures.items()):
                cmd+=["--texture",name+"="+str(img)]
            for name,(_,linear) in sorted(textures.items()):
                if linear:cmd+=["--linear-entry",name]
            run(cmd+["--output",str(ytd)],timeout=120)
            run([YTD,"validate","--input",str(ytd)],timeout=40)
            xmlroot=ET.Element("YmatMaterialLibrary",{
                "version":"2","schema":"northstarcpp.ymat.material_library.v2"})
            material_names=set()
            # Keep original stable YMAT member identities even when all
            # naked body triangles are intentionally hidden by the mask.
            # The member remains valid for inherited/other prefab references.
            material_sections=list(parts)
            covered_skin_ref=prefix+"/materials/appearance.ymat@skin_body"
            if not any(x["material"]==covered_skin_ref for x in material_sections):
                material_sections.insert(2,{"material":covered_skin_ref})
            for section in material_sections:
                if not section["material"].startswith(
                        prefix+"/materials/appearance.ymat@"):
                    continue  # Keep existing local YMAT member identity
                source=section["material"].split("@",1)[-1]
                if source in material_names:continue
                material_names.add(source)
                m=ET.SubElement(xmlroot,"Material",name=source,shader="pbr.default")
                ET.SubElement(m,"Surface",blend="masked" if source in detail else "opaque",
                              two_sided="false",alpha_cutoff="0.17" if source in detail else "0")
                values={}
                if source=="inner_business_0":
                    exact="characters/humanoid/variants/female_corporate_01/textures/distinct_appearance.ytd"
                    values={"base_color":exact+"@business_shirt_albedo",
                            "normal":exact+"@business_shirt_normal",
                            "roughness":exact+"@business_shirt_roughness"}
                elif source in ("hands","skin_body"):
                    values={"base_color":common+"@body_albedo",
                            "normal":common+"@body_normal",
                            "roughness":common+"@body_roughness"}
                elif source in detail:
                    values={"base_color":prefix+"/textures/appearance.ytd@"+detail[source]["albedo"],
                            "normal":prefix+"/textures/appearance.ytd@"+detail[source]["normal"]}
                else:
                    values={"base_color":prefix+"/textures/appearance.ytd@albedo",
                            "normal":prefix+"/textures/appearance.ytd@normal",
                            "roughness":prefix+"/textures/appearance.ytd@roughness"}
                    if "metallic" in textures:
                        values["metallic"]=prefix+"/textures/appearance.ytd@metallic"
                tex=ET.SubElement(m,"Textures")
                for channel,ref in values.items():
                    ET.SubElement(tex,"Texture",slot=channel,ref=ref)
                params=ET.SubElement(m,"Params")
                for key,typ,value in (
                    ("base_color","color","1,1,1,1"),
                    ("roughness","float",".65"),
                    ("metallic","float","0")):
                    ET.SubElement(params,"Param",name=key,type=typ,value=value)
            ET.indent(xmlroot,space="  ")
            xml=work/"appearance.ymat.xml"
            xml.write_bytes(ET.tostring(xmlroot,encoding="utf8",xml_declaration=True))
            packed=work/"appearance.ymat"
            run([YMAT,"pack","--input",str(xml),"--output",str(packed),"--force"],
                timeout=65)
            run([YMAT,"verify","--input",str(packed)],timeout=45)
            output=SHARED/prefix
            items=[
                (model,output/"models"/(style+".ydd")),
                (SHARED/"characters/humanoid/variants/female_urban_01/models/female_urban_01.skeleton.ymt",
                 output/"models"/(style+".skeleton.ymt")),
                (xml,output/"materials/appearance.ymat.xml"),
                (packed,output/"materials/appearance.ymat"),
                (ytd,output/"textures/appearance.ytd")]
            for src,dst in items:install(src,dst)
            record={
                "schema":"northstar.character.garment.v1",
                "id":style,"slot":"UpperBody",
                "runtimeModel":prefix+"/models/"+style+".ydd",
                "source":str(f),"source_sha256":digest(f),
                "source_original_mesh":original,"original_mlsetup":setup_key,
                "original_template":layer["material"],"original_normal":exact_normal,
                "original_uv_repeat":layer["tile"],"original_colorScale":layer["colorScale"],
                "native_joint_count":71,
                "vertices":sum(x["vertices"] for x in parts),
                "triangles":sum(x["triangles"] for x in parts),
                "sections":len(parts),"material_refs":len(material_names),
                "source_decal_materials":detail,
                "PBR_first_original_layer":True,"red4_all_layers":False,
                "authentic_inner_business_shirt":bool(inner),"fitProfile":coverage,
                "sourceOriginalBodyHqlSha256":body_entry[0]["sha256"],
                "sourceOriginalBodyHqlMesh":"t0_000_wa_base__full_hql.mesh",
                "gpuVisualVerified":False,
                "files":{str(dst.relative_to(SHARED)).replace("\\","/"):
                         hashlib.sha256(dst.read_bytes()).hexdigest()
                         for _,dst in items}
            }
            (output/"garment.json").write_text(json.dumps(record,indent=2)+"\n","utf8")
            results[style]=record
            print("GARMENT_READY",style,record["vertices"],
                  "vertices",record["triangles"],"triangles",
                  record["sections"],"sections",len(textures),"textures",flush=True)
    finally:
        hd.PREFIX,hd.MATERIAL_BASE=old
    catalog={
        "schema":"northstar.character.garment.catalog.v1",
        "slot":"UpperBody","garments":{k:{"model":v["runtimeModel"],
                    "source_original_mesh":v["source_original_mesh"]} for k,v in results.items()},
        "source_game_install_untouched":True,
        "visualApproval":{"formal_vest":"experimental-incomplete",
                          "lab_shirt":"experimental-incomplete",
                          "misty_blouse":"candidate",
                          "casual_tank":"candidate"}}
    root=SHARED/"characters/garments/catalog.json"
    root.parent.mkdir(parents=True,exist_ok=True)
    root.write_text(json.dumps(catalog,indent=2)+"\n","utf8")
    (WORK/"garment_sources_report.json").write_text(json.dumps(results,indent=2)+"\n","utf8")
    print("GARMENT_CATALOG",root,"COUNT",len(results),flush=True)
if __name__=="__main__":write_out()
