#!/usr/bin/env python3
"""Upgrade local NorthStar NPC crowd variants to original source-backed HD geometry.

Produces four distinct high-definition material variants (1k/2k source maps,
normals, roughness, 71-joint skinning). Uses existing original RED4 HD mesh
sources and retains low-detail crowd YDD in QA archives for future LODs.
Does not upscale crowd images or modify the original Cyberpunk installation.
"""
from __future__ import annotations
import copy
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
from tools.qa import build_female_urban_hd as hd
from tools.qa.import_cp77_humanoid_rigs import decode

SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
BASE=SHARED/"characters/humanoid/variants/female_urban_01"
QA=ROOT/"out/qa/npc_hd_quality_20261122"
STAGE=QA/"stage"
BACKUP=QA/"original_crowd_lod"
PACKER=ROOT.parent/"Tools/northstar-ymat-packer.exe"
MANIFEST=ROOT/"out/qa/cp77_npc_appearance_variants/manifest.json"
SOURCE_XML=BASE/"materials/hd_appearance.ymat.xml"
SOURCE_YTD=BASE/"textures/hd_appearance.ytd"
SOURCE_COMPANION=BASE/"models/female_urban_01.skeleton.ymt"
PROFILE={
 # Vest is a separate, real volumetric outer garment. Profiles use native
 # PBR base-color modulation while retaining original 1k/2k detailed maps.
 "female_corporate_01":{
   "vest":True,"sweater":(.57,.66,.78),"vest_color":(.48,.57,.65),
   "jeans":(.52,.61,.74),"hair":(.60,.46,.35),"shoes":(.62,.64,.69)},
 "female_casual_02":{
   "vest":False,"sweater":(1.,.86,.73),"vest_color":(.9,.8,.72),
   "jeans":(.80,.84,1.),"hair":(.91,.70,.46),"shoes":(.95,.92,.86)},
 "female_streetworn_01":{
   "vest":True,"sweater":(.67,.68,.46),"vest_color":(.75,.46,.33),
   "jeans":(.62,.64,.66),"hair":(.78,.73,.57),"shoes":(.58,.52,.46)},
 "female_punk_01":{
   "vest":True,"sweater":(.41,.33,.52),"vest_color":(.28,.29,.34),
   "jeans":(.36,.38,.43),"hair":(.75,.27,.39),"shoes":(.32,.31,.37)},
}
def digest(p:Path)->str:return hashlib.sha256(p.read_bytes()).hexdigest()
def archive_existing(src:Path,relative:Path):
    if not src.is_file():return
    target=BACKUP/relative
    target.parent.mkdir(parents=True,exist_ok=True)
    if target.exists():
        # Any changed source since first upgrade is an explicit integrity issue.
        # Once a file has been upgraded, the archived crowd copy is kept.
        return
    shutil.copy2(src,target)
    if digest(target)!=digest(src):
        raise OSError("Original crowd source backup mismatch: "+str(src))
def atomic_install(source:Path,dest:Path):
    dest.parent.mkdir(parents=True,exist_ok=True)
    if dest.exists() and digest(source)==digest(dest):return "VERIFIED"
    temporary=dest.with_name(dest.name+".npc_hd_pending")
    if temporary.exists():raise FileExistsError(temporary)
    try:
        shutil.copy2(source,temporary)
        if digest(temporary)!=digest(source):
            raise OSError("HD package hash mismatch")
        os.replace(temporary,dest)
    finally:
        if temporary.exists():temporary.unlink()
    return "INSTALLED"
def make_material(variant:str,colors:dict)->Path:
    tree=ET.parse(SOURCE_XML)
    items=tree.getroot().findall("Material")
    assert len(items)>=13
    for material in items:
        name=material.get("name","")
        group=("sweater" if name.startswith("sweater") else
               "vest_color" if name.startswith("vest") else
               "jeans" if name.startswith("jeans") else
               "hair" if name.startswith("hair") else
               "shoes" if name.startswith("sneakers") else None)
        if not group:continue
        p=material.find("./Params/Param[@name='base_color']")
        if p is None:raise ValueError("HD PBR base_color missing: "+name)
        color=colors[group]
        assert len(color)==3 and all(.15<=v<=1.0 for v in color)
        p.set("value",",".join(format(v,".4f") for v in color)+",1")
    ET.indent(tree,space="  ")
    directory=STAGE/variant
    directory.mkdir(parents=True,exist_ok=True)
    xml=directory/"hd_appearance.ymat.xml"
    ym=directory/"hd_appearance.ymat"
    tree.write(xml,encoding="utf8",xml_declaration=True)
    subprocess.run([str(PACKER),"pack","--input",str(xml),
                    "--output",str(ym),"--force"],
                   cwd=ROOT,check=True,capture_output=True,text=True,timeout=45)
    subprocess.run([str(PACKER),"verify","--input",str(ym)],
                   cwd=ROOT,check=True,capture_output=True,text=True,timeout=35)
    if not ym.read_bytes().startswith(b"NEF8"):raise ValueError("Material not NEF8")
    return ym
def main():
    # Do not overwrite the real RED4 garment/hair/face variants with
    # earlier same-geometry HD skins or lightweight crowd LOD.
    if MANIFEST.is_file():
        active=json.loads(MANIFEST.read_text("utf8"))
        if active.get("distinct_variation_upgrade"):
            raise RuntimeError(
                "Four source-backed distinct NPC variants are active. "
                "Rebuild with python -m tools.qa.build_cp77_distinct_hd_npcs; "
                "this legacy importer must not overwrite them.")
    if not all(p.is_file() for p in (SOURCE_XML,SOURCE_YTD,SOURCE_COMPANION,PACKER,MANIFEST)):
        raise FileNotFoundError("Canonical source HD model/material/tools not installed")
    aud=json.loads((BASE/"hd_import_audit.json").read_text("utf8"))
    if aud.get("vertex_count",0)<43000 or aud.get("triangle_count",0)<57000:
        raise ValueError("Canonical source is not the original high-poly model")
    # Verify original source geometry input hashes before repacking.
    for info in aud["source"].values():
        asset=BASE/Path(info["file"])
        if not asset.is_file() or digest(asset)!=info["sha256"]:
            raise ValueError("HD source missing or changed: "+str(asset))
    hd.validate_inputs()
    _,native,world=hd.target_skeleton()
    pieces=hd.from_base_body()
    for role,(filename,names) in hd.SOURCE_MODELS.items():
        source=(BASE/"source/hair/modern_bob.glb" if role=="hair"
                else BASE/"source/high_definition/models"/filename)
        pieces.extend(hd.read_source_glb(source,names,native,world))
    if len(pieces)!=13:raise AssertionError("Unexpected HD part composition")
    source_counts={p.name:(len(p.vertices),len(p.indices)//3) for p in pieces}
    meta=json.loads(MANIFEST.read_text("utf8"))
    by_id={v["id"]:v for v in meta["variants"]}
    emitted=[]
    for name,profile in PROFILE.items():
        old_prefix=hd.PREFIX
        old_material=hd.MATERIAL_BASE
        hd.PREFIX="characters/humanoid/variants/"+name
        hd.MATERIAL_BASE=hd.PREFIX+"/materials/hd_appearance.ymat@"
        try:
            # Only the vest is optional. Never remove skin, neckline, sleeves,
            # shoes, authentic hair strands or facial detail for performance.
            selected=[m for m in pieces if profile["vest"] or
                      not m.name.startswith("vest_")]
            blob,parts=hd.pack(selected,model_name=name)
        finally:
            hd.PREFIX=old_prefix;hd.MATERIAL_BASE=old_material
        vertices=sum(item["vertices"] for item in parts)
        triangles=sum(item["triangles"] for item in parts)
        if vertices<42000 or triangles<57000:
            raise ValueError("Refusing low-poly character import: "+name)
        directory=STAGE/name
        directory.mkdir(parents=True,exist_ok=True)
        built=directory/(name+".ydd")
        built.write_bytes(blob)
        if not blob.startswith(b"NEF8"):raise ValueError("HD YDD not NEF8")
        ym=make_material(name,profile)
        var=SHARED/"characters/humanoid/variants"/name
        model=var/"models"/(name+".ydd")
        material=var/"materials/hd_appearance.ymat"
        material_xml=var/"materials/hd_appearance.ymat.xml"
        archive_existing(model,Path(name)/"models"/model.name)
        archive_existing(var/"materials/appearance.ymat",
                         Path(name)/"materials/appearance.ymat")
        archive_existing(var/"textures/appearance.ytd",
                         Path(name)/"textures/appearance.ytd")
        model_state=atomic_install(built,model)
        mat_state=atomic_install(ym,material)
        atomic_install(directory/"hd_appearance.ymat.xml",material_xml)
        if not (var/"models"/(name+".skeleton.ymt")).is_file():
            atomic_install(SOURCE_COMPANION,var/"models"/(name+".skeleton.ymt"))
        # Original 2k textures stay in the canonical YTD and are referenced by
        # every variant-specific material; no fourfold VRAM/drive duplication.
        assembly_file=var/"assembly.json"
        assembly=json.loads(assembly_file.read_text("utf8"))
        assembly.update({
          "quality":"native-source-high-definition",
          "runtimeModel":"characters/humanoid/variants/"+name+"/models/"+name+".ydd",
          "nativeJointCount":71,
          "sourceJointCount":None,
          "parts":[{"slot":p["name"],"vertices":p["vertices"],
                    "triangles":p["triangles"],"material":p["material"]}
                   for p in parts],
          "materialLibrary":"characters/humanoid/variants/"+name+"/materials/hd_appearance.ymat",
          "textureDictionary":"characters/humanoid/variants/female_urban_01/textures/hd_appearance.ytd",
          "nativeSkinCompanion":"characters/humanoid/variants/"+name+"/models/"+name+".skeleton.ymt",
          "sourceHighDefinitionModel":"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd",
          "materialProfile":{k:v for k,v in profile.items()},
          "crowdLodArchived":str((BACKUP/Path(name)/"models"/(name+".ydd")).relative_to(ROOT)).replace("\\","/"),
          "gpuVisualVerified":False,
        })
        assembly_file.write_text(json.dumps(assembly,ensure_ascii=False,indent=2)+"\n","utf8")
        profile_file=SHARED/"characters"/name/"character.xml"
        if profile_file.is_file():
            doc=ET.parse(profile_file)
            resources=doc.getroot().find("Resources")
            if resources is not None:
                resources.set("material",assembly["materialLibrary"])
                resources.set("textures",assembly["textureDictionary"])
            ET.indent(doc,space="  ")
            doc.write(profile_file,encoding="utf8",xml_declaration=True)
        if name not in by_id:
            raise KeyError("Missing registered crowd variant: "+name)
        record=by_id[name]
        record["quality"]="original_HD_geometry_and_1k_2k_maps"
        record["hd_model"]=assembly["runtimeModel"]
        record["hd_vertices"]=vertices
        record["hd_triangles"]=triangles
        record["hd_sections"]=len(parts)
        record["texture_dictionary"]=assembly["textureDictionary"]
        record["variant_material"]=assembly["materialLibrary"]
        record["low_lod_archived"]=assembly["crowdLodArchived"]
        for destination in (model,material,var/"models"/(name+".skeleton.ymt")):
            ref=str(destination.relative_to(SHARED)).replace("\\","/")
            previous=next((x for x in record["files"]
                           if x["name"].replace("\\","/")==ref),None)
            payload={"name":ref,"status":"HD_INSTALLED",
                     "bytes":destination.stat().st_size,
                     "sha256":digest(destination)}
            if previous:previous.update(payload)
            else:record["files"].append(payload)
        emitted.append({"id":name,"vertices":vertices,"triangles":triangles,
                        "sections":len(parts),"model_sha256":digest(model),
                        "material_sha256":digest(material),
                        "shared_hd_ytd_sha256":digest(SOURCE_YTD),
                        "outer_garment":profile["vest"],
                        "material_profile":profile,"gpu_visual_verified":False})
        print("HD_READY",name,vertices,"vertices",triangles,"triangles",
              len(parts),"sections",model_state,mat_state,flush=True)
    meta["quality_upgrade"]={
      "schema":"northstar.character.hd_crowd_upgrade.v1",
      "canonical_hd_source":"female_urban_01",
      "hd_source_vertices":aud["vertex_count"],
      "hd_source_triangles":aud["triangle_count"],
      "shared_hd_texture":str(SOURCE_YTD.relative_to(SHARED)).replace("\\","/"),
      "variants":emitted,
      "original_game_installation_untouched":True,
      "low_polygon_assets_backed_up":True,
      "limitations":[
        "Only available original HD RED4 body/head/sweater/vest/jeans/shoes/hair sources used",
        "Outfit color palettes and outer vest use source PBR, not newly authored garments",
        "Face morph and hair physics remain unverified",
        "Actual GPU visual QA still required before production acceptance"]
    }
    MANIFEST.write_text(json.dumps(meta,ensure_ascii=False,indent=2)+"\n","utf8")
    QA.mkdir(parents=True,exist_ok=True)
    (QA/"report.json").write_text(json.dumps(meta["quality_upgrade"],indent=2)+"\n","utf8")
    print("HD_UPGRADE_COMPLETE",len(emitted),"report",QA/"report.json",flush=True)
if __name__=="__main__":
    main()
