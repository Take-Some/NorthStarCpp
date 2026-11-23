#!/usr/bin/env python3
"""Author four independently sculpted/source-backed Cyberpunk outfits for NorthStar.

The variant geometry is *not* an HD recolor: four unique source garment
assemblies, two new original head meshes, two alternate original hairstyles,
different pants/shoes and native RED4 bind-pose-compatible eight-weight YDDs.

PBR output is source-authentic first layer of the original RED4 MLSetup, with
the source MLTemplate color/roughness, matching source global normal map and
original hair/head skin textures. The complete RED4 MLMask multilayer shader
is NOT emulated; the exact CR2W setup/mask is retained for future parity.

For private local use only: requires the owner's Cyberpunk 2077 assets.
"""
from __future__ import annotations
from pathlib import Path
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
import zlib
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import build_female_urban_hd as hd

SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
BASE=SHARED/"characters/humanoid/variants/female_urban_01"
WORK=ROOT/"out/qa/cp77_real_variants"
BACKUP=WORK/"prior_hd_color_variants"
STAGE=WORK/"native_staging"
MAGICK=ROOT.parent/"Tools/toolbelt/third_party/imagemagick/bin/magick.exe"
YTD=ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.cmd"
YMAT=ROOT.parent/"Tools/northstar-ymat-packer.exe"
MANIFEST=ROOT/"out/qa/cp77_npc_appearance_variants/manifest.json"
ASSEMBLIES={
    "female_corporate_01":{
        "head":"business_head","hair":"corporate_hair",
        "top":"business_shirt","outer":"business_jacket",
        "pants":"canonical_jeans","shoes":"business_shoes",
        "hair_color":"#594039"},
    "female_casual_02":{
        "head":"canonical_head","hair":"pixie_hair",
        "top":"casual_tee","outer":None,
        "pants":"canonical_jeans","shoes":"canonical_sneakers",
        "hair_color":"#aa8058"},
    "female_streetworn_01":{
        "head":"street_head","hair":"canonical_hair",
        "top":"workwear_shirt","outer":"street_jacket",
        "pants":"street_pants","shoes":"street_boots",
        "hair_color":"#49413b"},
    "female_punk_01":{
        "head":"canonical_head","hair":"pixie_hair",
        "top":"punk_torn","outer":"punk_bomber",
        "pants":"punk_pants","shoes":"street_boots",
        "hair_color":"#a33b53"},
}
SOURCE_ROLE={
"business_shirt":"shirt_business","casual_tee":"shirt_casual",
"workwear_shirt":"shirt_workwear","punk_torn":"shirt_punk",
"business_jacket":"jacket_business","street_jacket":"jacket_street",
"punk_bomber":"jacket_punk","street_pants":"pants_street",
"punk_pants":"pants_punk","business_shoes":"shoes_business",
"street_boots":"shoes_boots","pixie_hair":"hair_pixie",
"corporate_hair":"hair_corporate","street_head":"face_street",
"business_head":"face_business",
}
ML_SETUPS={
"business_shirt":"default",
"casual_tee":"ml_t1_019_wa_tshirt__short",
"workwear_shirt":"ml_t1_007_ma_shirt__lumberjack",
"punk_torn":"ml_t1_074_wa_tank__torn_shirt_grey_",
"business_jacket":"ml_t2_120_wa_jacket__suit_01",
"street_jacket":"ml_t2_088_wa_jacket__rogue",
"punk_bomber":"ml_t2_098_wa_jacket__bomber_jacket",
"street_pants":"ml_l1_004_ma_pants__sweatpants",
"punk_pants":"ml_l1_063_pwa_pants__leather",
"business_shoes":"ml_s1_027_wa_shoe__heel_pointy",
"street_boots":"ml_s1_066_ma_boot__bovver",
}
EXTRA_BODY=(("section_00","skin_chest"),("section_02","skin_stomach"),
            ("section_03","skin_hips"),("section_08","skin_shoulders"),
            ("section_09","skin_forearms"))
def digest(f:Path)->str:return hashlib.sha256(f.read_bytes()).hexdigest()
def resolve_png(folder:Path,source:str)->Path:
    expected=folder/Path(source.replace("\\","/").replace(".xbm",".png"))
    if expected.is_file():return expected
    matches=[p for p in folder.rglob(expected.name) if p.is_file()]
    if len(matches)!=1:raise FileNotFoundError("Ambiguous or missing RED4 texture: "+source)
    return matches[0]
def run(args,timeout=100):
    p=subprocess.run([str(x) for x in args],cwd=ROOT,
                     stdout=subprocess.PIPE,stderr=subprocess.PIPE,
                     text=True,errors="replace",timeout=timeout)
    if p.returncode!=0:
        raise RuntimeError(str(args[:3])+" returned "+str(p.returncode)+
                           ": "+p.stdout[-900:]+p.stderr[-900:])
    return p.stdout
def tile(source:Path,target:Path,size:int,repeat:float,tint=None):
    if target.is_file():return
    target.parent.mkdir(parents=True,exist_ok=True)
    tile_width=max(8,round(size/max(1.,repeat)))
    scaled=target.with_name(target.stem+".source-tile.png")
    try:
        run([MAGICK,source,"-resize",f"{tile_width}x{tile_width}!",
             "-define","png:color-type=6",scaled])
        cmd=[MAGICK,"-size",f"{size}x{size}","tile:"+str(scaled)]
        if tint:
            for channel,value in zip("RGB",tint):
                cmd+=["-channel",channel,"-evaluate","Multiply",f"{value:.9f}"]
            cmd+=["+channel"]
        cmd+=["-alpha","on","-define","png:color-type=6",target]
        run(cmd,timeout=125)
    finally:
        scaled.unlink(missing_ok=True)
def source_normal(source:Path,target:Path):
    if target.is_file():return
    target.parent.mkdir(parents=True,exist_ok=True)
    run([MAGICK,source,"-channel","B","-fx",
         "0.5+0.5*sqrt(max(0,1-(2*u.r-1)*(2*u.r-1)-(2*u.g-1)*(2*u.g-1)))",
         "+channel","-define","png:color-type=6",target],timeout=80)
def tint_hair(target:Path,color:str):
    if target.is_file():return
    original=BASE/"source/hair/hair_albedo.png"
    run([MAGICK,original,"-colorspace","gray","-auto-level",
         "-fill",color,"-colorize","48%",
         "-define","png:color-type=6",target],timeout=35)
def backup(source:Path,relative:Path):
    if not source.is_file():return
    d=BACKUP/relative
    d.parent.mkdir(parents=True,exist_ok=True)
    if not d.exists():shutil.copy2(source,d)
def install(source:Path,target:Path):
    target.parent.mkdir(parents=True,exist_ok=True)
    if target.is_file() and digest(source)==digest(target):return
    temp=target.with_name(target.name+".distinct_hd_pending")
    try:
        shutil.copy2(source,temp)
        if digest(temp)!=digest(source):raise IOError("Asset copy integrity mismatch")
        os.replace(temp,target)
    finally:temp.unlink(missing_ok=True)
def legacy_body_underlay():
    path=BASE/"models/female_body_base.ydd"
    data=path.read_bytes()
    comp,length=struct.unpack_from("<QQ",data,16)
    content=zlib.decompress(data[-comp:],-15)
    if len(content)!=length:raise ValueError("Invalid original human body YDD")
    cursor=struct.unpack_from("<Q",content,32)[0]+72
    count=struct.unpack_from("<I",content,56)[0]
    found=[]
    for _ in range(count):
        name_off,mat_off,nv,ni,*_=struct.unpack_from("<4I6f2I",content,cursor)
        name=content[120+name_off:content.index(b"\0",120+name_off)].decode("utf8")
        cursor+=48
        if name in dict(EXTRA_BODY):
            verts=[]
            for i in range(nv):
                original=struct.unpack_from("<8f",content,cursor+i*32)
                skel=cursor+nv*32+i*48
                bone_0=struct.unpack_from("<4H",content,skel)
                weight_0=struct.unpack_from("<4f",content,skel+8)
                bone_1=struct.unpack_from("<4H",content,skel+24)
                weight_1=struct.unpack_from("<4f",content,skel+32)
                verts.append((tuple(original[:3]),tuple(original[3:6]),
                              tuple(original[6:8]),list(bone_0+bone_1),
                              list(weight_0+weight_1)))
            indexes=list(struct.unpack_from("<"+str(ni)+"I",content,cursor+nv*80))
            found.append(hd.Mesh(dict(EXTRA_BODY)[name]+"_skinned",
                                 "skin_body",verts,indexes,
                                 {"source":"original_71_joint_body_underlay"}))
        cursor+=nv*80+ni*4
    if len(found)!=len(EXTRA_BODY):
        raise ValueError("Original native body underlay incomplete")
    return found
def main():
    if not all(p.is_file() for p in (MAGICK,YTD,YMAT,MANIFEST)):
        raise FileNotFoundError("Required NorthStar asset cooking tool missing")
    inventory=json.loads((WORK/"source_inventory.json").read_text("utf8"))["source_items"]
    dependencies=json.loads((WORK/"source_material_dependencies.json").read_text("utf8"))["items"]
    setups=json.loads((WORK/"source_setup_layers.json").read_text("utf8"))
    _,native,world=hd.target_skeleton()
    hd_base=BASE/"source/high_definition/models"
    core_skin=hd.from_base_body()
    core_skin+=legacy_body_underlay()
    source_cache={}
    source_glbs={}
    for tag,item in inventory.items():
        paths=item.get("glb",[])
        if len(paths)!=1:raise FileNotFoundError("Original skinned GLB missing: "+tag)
        f=Path(paths[0]["path"])
        if not f.is_file() or digest(f)!=paths[0]["sha256"]:
            raise ValueError("Original source hash mismatch: "+tag)
        source_glbs[tag]=f
        from tools.qa.build_native_female_character import read_glb
        gltf,_=read_glb(f)
        roles=tuple(SOURCE_ROLE[tag]+"_"+str(i) for i in range(len(gltf.get("meshes",[]))))
        source_cache[tag]=hd.read_source_glb(f,roles,native,world)
        if sum(len(x.vertices) for x in source_cache[tag])<300:
            raise ValueError("Original skinned section unusually small: "+tag)
    source_cache["canonical_head"]=hd.read_source_glb(
        hd_base/"h0_009_wa_c__young.glb",("face","face_details"),native,world)
    source_cache["canonical_hair"]=hd.read_source_glb(
        BASE/"source/hair/modern_bob.glb",("hair",),native,world)
    source_cache["canonical_jeans"]=hd.read_source_glb(
        hd_base/"l1_012_pwa_pants__jeans_tight.glb",("jeans",),native,world)
    source_cache["canonical_sneakers"]=hd.read_source_glb(
        hd_base/"s1_068_wa_shoe__sneakers.glb",
        ("sneakers_body","sneakers_details"),native,world)
    template_by_name={f.name.removesuffix(".mltemplate.json"):
        json.loads(f.read_text("utf8"))["Data"]["RootChunk"]
        for f in (WORK/"templates_json").rglob("*.mltemplate.json")}
    source_tex=WORK/"dependencies_textures_raw"
    template_tex=WORK/"template_texture_png"
    # Dynamic variants keep original rig / face and garment material source.
    material_inventory=[]
    old_prefix,old_base=hd.PREFIX,hd.MATERIAL_BASE
    original_manifest=json.loads(MANIFEST.read_text("utf8"))
    report={}
    try:
        for name,profile in ASSEMBLIES.items():
            prefix="characters/humanoid/variants/"+name
            hd.PREFIX=prefix
            hd.MATERIAL_BASE=prefix+"/materials/distinct_appearance.ymat@"
            stage=STAGE/name
            stage.mkdir(parents=True,exist_ok=True)
            mesh=[*core_skin]
            components={}
            for tag in ("head","top","outer","pants","shoes","hair"):
                ref=profile[tag]
                if ref is None:continue
                components[tag]=ref
                mesh.extend(source_cache[ref])
            if len({x.name for x in mesh})!=len(mesh):
                raise ValueError("Duplicate source mesh section name: "+name)
            modelbytes,sections=hd.pack(mesh,model_name=name)
            if not modelbytes.startswith(b"NEF8"):
                raise ValueError("Native model pack failed")
            model_file=stage/(name+".ydd")
            model_file.write_bytes(modelbytes)
            texroot=stage/"textures"
            texroot.mkdir(exist_ok=True)
            textures={}
            material_infos={}
            def put_tex(key,path,linear=False):
                if key in textures and textures[key][0]!=path:
                    raise ValueError("Duplicate texture name")
                textures[key]=(path,linear)
            # Original common body/face source and hair fall back to the HD
            # canonical YTD, so don't duplicate textures into every variant.
            common="characters/humanoid/variants/female_urban_01/textures/hd_appearance.ytd"
            for tag,ref in components.items():
                if ref not in ML_SETUPS:continue
                recipe=ML_SETUPS[ref]
                lay=setups[recipe][0]
                template_name=Path(lay["material"].replace("\\","/")).name.removesuffix(".mltemplate")
                tm=template_by_name[template_name]
                colors={x["n"]["$value"]:x["v"]["Elements"]
                        for x in tm["overrides"]["colorScale"]}
                color=colors.get(lay["colorScale"])
                if color is None or len(color)!=3:
                    raise ValueError("Original RED4 tint not resolved: "+ref)
                resolution=2048
                files={}
                for suffix,entry in (("albedo","colorTexture"),
                                     ("roughness","roughnessTexture"),
                                     ("metallic","metalnessTexture")):
                    depot=tm.get(entry,{}).get("DepotPath",{}).get("$value")
                    if not depot or depot.endswith(("\\black.xbm","\\white.xbm")):
                        continue
                    source=resolve_png(template_tex,depot)
                    target=texroot/(ref+"_"+suffix+".png")
                    tile(source,target,resolution,float(lay["tile"]),
                         color if suffix=="albedo" else None)
                    put_tex(ref+"_"+suffix,target,suffix!="albedo")
                    files[suffix]=ref+"_"+suffix
                sections_meta=dependencies.get(source_glbs[ref].stem,{}).get("sections",[])
                source_normal_ref=next((s.get("normal") for s in sections_meta
                                        if s.get("normal")),None)
                if source_normal_ref:
                    original=resolve_png(source_tex,source_normal_ref)
                    target=texroot/(ref+"_normal.png")
                    source_normal(original,target)
                    put_tex(ref+"_normal",target,True)
                    files["normal"]=ref+"_normal"
                elif "normal" not in files:
                    raise ValueError("Original source normal map missing: "+ref)
                if "albedo" not in files or "roughness" not in files:
                    raise ValueError("Source PBR material base incomplete: "+ref)
                material_infos[ref]={
                    "original_source_model":str(source_glbs[ref]),
                    "original_setup":recipe,
                    "template":lay["material"],
                    "source_color_scale":lay["colorScale"],
                    "original_tint":color,
                    "original_uv_tile":lay["tile"],
                    "files":files,"normal_source":source_normal_ref,
                    "baked_single_layer":True,
                    "complete_red4_mlmask_parity":False}
            # RED4 stitches/threads/zippers have their own original decal
            # UVs and materials. Never paint them with the garment base layer.
            detail_materials={}
            for garment in components.values():
                if garment not in ML_SETUPS:continue
                meta=dependencies[source_glbs[garment].stem]["sections"]
                for segment in range(len(source_cache[garment])):
                    src_material=meta[segment]
                    if src_material.get("mlsetup"):
                        continue
                    images=src_material.get("images",[])
                    decal_albedo=next((x for x in images
                        if "garment_decals_d0" in x.lower()),None)
                    decal_normal=next((x for x in images
                        if "garment_decals_n0" in x.lower()),None)
                    if not decal_albedo or not decal_normal:
                        raise ValueError("RED4 detail section material is not mapped: "+
                                         garment+" "+str(segment))
                    key=SOURCE_ROLE[garment]+"_"+str(segment)
                    albedo=texroot/(key+"_decal_albedo.png")
                    if not albedo.exists():
                        shutil.copy2(resolve_png(source_tex,decal_albedo),albedo)
                    normal=texroot/(key+"_decal_normal.png")
                    source_normal(resolve_png(source_tex,decal_normal),normal)
                    put_tex(key+"_decal_albedo",albedo)
                    put_tex(key+"_decal_normal",normal,True)
                    detail_materials[key]={"name":src_material["source_material"],
                        "base_color":key+"_decal_albedo",
                        "normal":key+"_decal_normal",
                        "original_albedo":decal_albedo,
                        "original_normal":decal_normal}
                    material_infos[garment].setdefault("native_decal_sections",{})[
                        key]=detail_materials[key]
            hair_file=texroot/"hair_albedo.png"
            tint_hair(hair_file,profile["hair_color"])
            put_tex("hair_albedo",hair_file)
            # Original alternate face geometry has separate normal and skin
            # textures. Default neck/hands/torso remain canonical human skin.
            if profile["head"] in ("business_head","street_head"):
                face_meta=dependencies[source_glbs[profile["head"]].stem]
                normal_ref=next((v.get("normal") for v in face_meta["sections"]
                                 if v.get("normal")),None)
                if not normal_ref:raise ValueError("Head source normal missing")
                new_normal=texroot/"face_normal.png"
                source_normal(resolve_png(source_tex,normal_ref),new_normal)
                put_tex("face_normal",new_normal,True)
                original_head_albedo=(
                    "base\\characters\\head\\wa\\h0_000_wa_c__basehead"
                    "\\textures\\h0_000_wa_c__basehead_d03.xbm")
                srcface=resolve_png(source_tex,original_head_albedo)
                destface=texroot/"face_albedo.png"
                if not destface.exists():shutil.copy2(srcface,destface)
                put_tex("face_albedo",destface)
            ytd=stage/"distinct_appearance.ytd"
            args=[YTD,"pack"]
            for texname,(img,linear) in sorted(textures.items()):
                args+=["--texture",texname+"="+str(img)]
            for texname,(_,linear) in sorted(textures.items()):
                if linear:args+=["--linear-entry",texname]
            args+=["--output",str(ytd)]
            run(args,timeout=140)
            run([YTD,"validate","--input",str(ytd)],timeout=50)
            if ytd.read_bytes()[:4]!=b"NEF8":
                raise ValueError("Variant texture dictionary invalid")
            # One material per native mesh slot. Each original garment uses its
            # *own* original source-derived color/roughness/global normal.
            rootxml=ET.Element("YmatMaterialLibrary",{
                "version":"2","schema":"northstarcpp.ymat.material_library.v2"})
            names={}
            for part in sections:
                fullname=part["name"]
                role=fullname[:-8] if fullname.endswith("_skinned") else fullname
                lookup=part["material"].split("@",1)[-1]
                if lookup in names:continue
                names[lookup]=True
                m=ET.SubElement(rootxml,"Material",
                                name=lookup,shader="pbr.default")
                is_hair=lookup=="hair" or lookup.startswith("hair_")
                is_decal=lookup in detail_materials
                ET.SubElement(m,"Surface",{
                    "blend":"masked" if is_hair or is_decal else "opaque",
                    "two_sided":"true" if is_hair else "false",
                    "alpha_cutoff":"0.20" if is_hair or is_decal else "0"})
                tex=ET.SubElement(m,"Textures")
                material_source=next((tag for tag in ML_SETUPS
                     if lookup.startswith(SOURCE_ROLE[tag]+"_")),None)
                if is_hair:
                    binding={"base_color":prefix+"/textures/distinct_appearance.ytd@hair_albedo"}
                elif lookup.startswith("face_business_") or lookup.startswith("face_street_"):
                    binding={"base_color":prefix+"/textures/distinct_appearance.ytd@face_albedo",
                             "normal":prefix+"/textures/distinct_appearance.ytd@face_normal",
                             "roughness":common+"@face_roughness"}
                elif is_decal:
                    files=detail_materials[lookup]
                    binding={
                        "base_color":prefix+"/textures/distinct_appearance.ytd@"+files["base_color"],
                        "normal":prefix+"/textures/distinct_appearance.ytd@"+files["normal"]}
                elif material_source:
                    files=material_infos[material_source]["files"]
                    binding={"base_color":prefix+"/textures/distinct_appearance.ytd@"+files["albedo"],
                             "normal":prefix+"/textures/distinct_appearance.ytd@"+files["normal"],
                             "roughness":prefix+"/textures/distinct_appearance.ytd@"+files["roughness"]}
                    if "metallic" in files:
                        binding["metallic"]=prefix+"/textures/distinct_appearance.ytd@"+files["metallic"]
                elif lookup in ("neck","hands","skin_body"):
                    binding={"base_color":common+"@body_albedo",
                             "normal":common+"@body_normal",
                             "roughness":common+"@body_roughness"}
                elif lookup in ("face","face_details"):
                    binding={"base_color":common+"@face_albedo",
                             "normal":common+"@face_normal",
                             "roughness":common+"@face_roughness"}
                elif lookup=="jeans":
                    binding={"base_color":common+"@jeans_albedo",
                             "normal":common+"@jeans_normal",
                             "roughness":common+"@jeans_roughness"}
                elif lookup.startswith("sneakers"):
                    binding={"base_color":common+"@shoes_albedo",
                             "normal":common+"@shoes_normal"}
                else:
                    raise ValueError("Unmapped section source material: "+lookup)
                for slot,ref in binding.items():
                    ET.SubElement(tex,"Texture",slot=slot,ref=ref)
                ps=ET.SubElement(m,"Params")
                for key,kind,value in (
                    ("base_color","color","1,1,1,1"),
                    ("roughness","float","0.42" if is_hair else "0.50" if is_decal else "0.69"),
                    ("metallic","float","0.32" if is_decal else "0")):
                    ET.SubElement(ps,"Param",name=key,type=kind,value=value)
            ET.indent(rootxml,space="  ")
            xmlfile=stage/"distinct_appearance.ymat.xml"
            xmlfile.write_bytes(ET.tostring(rootxml,encoding="utf8",
                                             xml_declaration=True))
            packed=stage/"distinct_appearance.ymat"
            run([YMAT,"pack","--input",str(xmlfile),
                 "--output",str(packed),"--force"],timeout=60)
            run([YMAT,"verify","--input",str(packed)],timeout=45)
            if len(names)!=len(rootxml.findall("Material")):
                raise ValueError("Not all sections have a material")
            var=SHARED/prefix
            resources=[
                (model_file,var/"models"/(name+".ydd")),
                (packed,var/"materials/distinct_appearance.ymat"),
                (xmlfile,var/"materials/distinct_appearance.ymat.xml"),
                (ytd,var/"textures/distinct_appearance.ytd")]
            for src,dst in resources:
                if dst.exists():
                    backup(dst,Path(name)/dst.relative_to(var))
                install(src,dst)
            if not (var/"models"/(name+".skeleton.ymt")).is_file():
                install(BASE/"models/female_urban_01.skeleton.ymt",
                        var/"models"/(name+".skeleton.ymt"))
            descriptor=var/"assembly.json"
            if descriptor.is_file():
                backup(descriptor,Path(name)/"assembly.json")
                old=json.loads(descriptor.read_text("utf8"))
            else:old={}
            old.update({
                "schema":"northstar.character.assembly.v1",
                "id":name,
                "quality":"real-original-RED4-distinct-outfit",
                "runtimeModel":prefix+"/models/"+name+".ydd",
                "nativeJointCount":71,
                "skeleton":"characters/humanoid/skeletons/female_base.ymt",
                "nativeSkinCompanion":prefix+"/models/"+name+".skeleton.ymt",
                "parts":[{"slot":p["name"],"vertices":p["vertices"],
                          "triangles":p["triangles"],"material":p["material"]}
                         for p in sections],
                "sourceParts":components,
                "materialLibrary":prefix+"/materials/distinct_appearance.ymat",
                "textureDictionary":prefix+"/textures/distinct_appearance.ytd",
                "sharedSkinTextures":common,
                "sourceMaterialRecipes":material_infos,
                "red4_mlmask_parity":False,
                "gpuVisualVerified":False,
                "hairRigFidelityVerified":not any(
                    part.get("hair_fidelity_unverified",False)
                    for part in sections)})
            descriptor.write_text(json.dumps(old,indent=2,ensure_ascii=False)+"\n","utf8")
            character=SHARED/"characters"/name/"character.xml"
            if character.is_file():
                doc=ET.parse(character)
                resources_el=doc.getroot().find("Resources")
                if resources_el is not None:
                    resources_el.set("model",old["runtimeModel"])
                    resources_el.set("material",old["materialLibrary"])
                    resources_el.set("textures",old["textureDictionary"])
                    resources_el.set("assembly",prefix+"/assembly.json")
                ET.indent(doc,space="  ")
                doc.write(character,encoding="utf8",xml_declaration=True)
            record=next(v for v in original_manifest["variants"] if v["id"]==name)
            record.update({
                "quality":old["quality"],"sourceParts":components,
                "hd_vertices":sum(x["vertices"] for x in sections),
                "hd_triangles":sum(x["triangles"] for x in sections),
                "hd_sections":len(sections),
                "variant_material":old["materialLibrary"],
                "texture_dictionary":old["textureDictionary"],
                "complete_multilayer_parity":False})
            # Update checksums and path ownership with no invented source names.
            for src,dst in resources:
                ref=str(dst.relative_to(SHARED)).replace("\\","/")
                entry=next((x for x in record["files"]
                    if x["name"].replace("\\","/")==ref),None)
                update={"name":ref,"status":"DISTINCT_HD_INSTALLED",
                        "bytes":dst.stat().st_size,"sha256":digest(dst)}
                if entry:entry.update(update)
                else:record["files"].append(update)
            report[name]={
                "parts":components,
                "section_count":len(sections),
                "vertices":sum(x["vertices"] for x in sections),
                "triangles":sum(x["triangles"] for x in sections),
                "model_sha256":digest(var/"models"/(name+".ydd")),
                "material_sha256":digest(var/"materials/distinct_appearance.ymat"),
                "texture_sha256":digest(var/"textures/distinct_appearance.ytd"),
                "texture_count":len(textures),
                "material_count":len(names),
                "original_source_meshes":{k:str(source_glbs[k]) for k in components.values() if k in source_glbs},
                "original_bind_compatible":True,
                "material_source_provenance":material_infos,
                "full_red4_multilayer_gpu_parity":False,
                "gpu_visual_verified":False}
            print("DISTINCT_HD",name,
                  "VERT",report[name]["vertices"],
                  "TRIS",report[name]["triangles"],
                  "SECTIONS",report[name]["section_count"],
                  "TEXTURES",report[name]["texture_count"],flush=True)
    finally:
        hd.PREFIX,hd.MATERIAL_BASE=old_prefix,old_base
    # A base re-import must invalidate prior masked-layer metadata until
    # the exact original RED4 layers have been cooked again.
    original_manifest.pop("red4_source_layer_upgrade",None)
    original_manifest["distinct_variation_upgrade"]={
        "schema":"northstar.cp77.true_geometry_variations.v1",
        "count":len(report),
        "variants":report,
        "source_game_install_modified":False,
        "full_RED4_mlmask_shading":False,
        "renderer_visual_accepted":False,
    }
    MANIFEST.write_text(json.dumps(original_manifest,indent=2,
                                   ensure_ascii=False)+"\n","utf8")
    reportfile=WORK/"distinct_variations_report.json"
    reportfile.write_text(json.dumps(original_manifest["distinct_variation_upgrade"],
                                     indent=2,ensure_ascii=False)+"\n","utf8")
    print("REPORT",reportfile,flush=True)
    if (WORK/"npc_source_masks.json").is_file():
        # Native mask composition is part of the asset cooking pipeline,
        # not a manually forgotten one-off rebind.
        subprocess.run([sys.executable,
            str(ROOT/"tools/qa/apply_cp77_npc_red4_layers.py")],
            cwd=ROOT,check=True,timeout=190)
if __name__=="__main__":main()
