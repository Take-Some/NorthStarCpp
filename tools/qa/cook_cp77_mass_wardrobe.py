#!/usr/bin/env python3
"""Cook the first verified RED4 wardrobe batch to native NorthStar QA candidates.

Geometry is source-backed LOD1. Clothing materials preserve one original
MLSetup layer as a PBR approximation; RED4 full mask/microblend parity and
dynamic strand-bone simulation are NOT implied. All work is local and opt-in.
"""
from __future__ import annotations
from collections import Counter
import hashlib
import json
from pathlib import Path
import os
import subprocess
import xml.etree.ElementTree as ET
from tools.qa import cook_character_wardrobe as w
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa.cook_cp77_male_diversity import mesh_part
from tools.qa.build_cp77_male_urban import male_extra_joint
from tools.qa.build_native_female_character import read_glb

STAGE=w.ROOT.parent/"TMP/CP77WardrobeRegistry"
RAW=STAGE/"raw"
TOOLS=w.ROOT.parent/"Tools/third_party/WolvenKitCLI"
CLI=TOOLS/"10.0.0-beta.1/WolvenKit.CLI.exe"
GAME=Path(r"C:\Games\Cyberpunk 2077")
PREFIX="characters/wardrobe/materials/mass_import_v2_qa"
ASSETS=[
 ("cp77_female_midlength_wavy","hh_061_wa__midlength_wavy","Hair","female_base"),
 ("cp77_male_midlength_wavy","hh_061_ma__midlength_wavy","Hair","male_base_deformation_driven"),
 ("cp77_female_messy_bob","hh_063_wa__messy_bob","Hair","female_base"),
 ("cp77_male_messy_bob","hh_063_ma__messy_bob","Hair","male_base_deformation_driven"),
 ("cp77_female_chinos","l1_085_wa_pants__chinos","LowerBody","female_base"),
 ("cp77_male_chinos","l1_085_ma_pants__chinos","LowerBody","male_base_deformation_driven"),
 ("cp77_female_velcro_boots","s1_031_wa_boot__velcro","Footwear","female_base"),
 ("cp77_male_fleece_jacket","t2_048_ma_jacket__fleece","Outerwear","male_base_deformation_driven"),
]
BATCH=json.loads((w.ROOT/"tools/qa/cp77_wardrobe_batch_v2.json").read_text("utf8"))
assert BATCH["schema"]=="northstar.cp77.wardrobe.import-batch.v1"
ASSETS.extend((x["id"],x["stem"],x["category"],x["rig"]) for x in BATCH["items"])
VARIATIONS={
 "cp77_female_chinos_black":("l1_085_wa_pants__chinos","LowerBody","female_base","black"),
 "cp77_male_chinos_navy":("l1_085_ma_pants__chinos","LowerBody","male_base_deformation_driven","navy"),
 "cp77_male_fleece_black":("t2_048_ma_jacket__fleece","Outerwear","male_base_deformation_driven","black"),
 "cp77_female_velcro_pink":("s1_031_wa_boot__velcro","Footwear","female_base","pink"),
 "cp77_female_tshirt_green":("t1_019_wa_tshirt__short","UpperBody","female_base","green"),
 "cp77_male_tshirt_blue":("t1_019_ma_tshirt__short","UpperBody","male_base_deformation_driven","blue"),
 "cp77_female_latino_red":("s1_051_wa_shoe__latino","Footwear","female_base","red"),
 "cp77_male_suit_pants_black":("l1_052_ma_pants__suit_paulnight","LowerBody","male_base_deformation_driven","black")}
ASSETS.extend((id,stem,category,rig) for id,(stem,category,rig,appearance) in VARIATIONS.items())
assert len({x[0] for x in ASSETS})==len(ASSETS)
def source_entries():
    records=[]
    for name in ("first_batch.json","second_batch.json"):
        path=STAGE/name
        if path.is_file():records.extend(json.loads(path.read_text("utf8"))["extracted"])
    return records

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def data(path):return json.loads(path.read_text("utf-8-sig"))["Data"]["RootChunk"]
def dep(o):return o.get("DepotPath",{}).get("$value") if isinstance(o,dict) else None
def xpath(s):return RAW/Path(s.replace("\\","/"))
def first_layer(src,appearance_name="default"):
    mesh=data(xpath(src+".json"))
    appearances=[a["Data"] for a in mesh.get("appearances",[]) if a.get("Data")]
    if not appearances:raise ValueError("No material appearances "+src)
    default=next((a for a in appearances if a.get("name",{}).get("$value")==appearance_name),appearances[0])
    selected=default["chunkMaterials"][0]["$value"]
    entry=next(x for x in mesh["materialEntries"] if x["name"]["$value"]==selected)
    if not entry["isLocalInstance"]:raise ValueError("Expected local material "+src)
    local=mesh["localMaterialBuffer"]["materials"][entry["index"]]
    setup=next((dep(v.get("MultilayerSetup")) for v in local.get("values",[]) if dep(v.get("MultilayerSetup"))),None)
    if not setup:raise ValueError("Missing MLSetup "+src)
    spec=data(xpath(setup+".json"))
    if not spec.get("layers"):raise ValueError("Empty MLSetup "+setup)
    layer=spec["layers"][0]
    template=dep(layer["material"])
    if not template:raise ValueError("Missing source MLTemplate")
    t=data(xpath(template+".json"))
    channels={"base_color":"colorTexture","normal":"normalTexture","roughness":"roughnessTexture"}
    textures={key:dep(t.get(lookup)) for key,lookup in channels.items()}
    if not all(textures.values()):raise ValueError("Incomplete first-layer PBR: "+src)
    for ref in textures.values():
        if not xpath(ref).is_file():raise FileNotFoundError(ref)
    scale=layer.get("colorScale",{}).get("$value")
    palette={v["n"]["$value"]:v["v"]["Elements"]
             for v in t.get("overrides",{}).get("colorScale",[])}
    if scale in palette:
        tint=tuple(float(x) for x in palette[scale])
    elif scale in ("null","null_null",None):
        tint=(1.,1.,1.)
    else:
        raise ValueError("Missing original color scale "+str(scale))
    if len(tint)!=3 or not all(0<=x<=1 for x in tint):
        raise ValueError("Invalid original colorScale tint")
    return dict(sourceSetup=setup,sourceTemplate=template,sourceColorScale=layer.get("colorScale",{}).get("$value"),sourceMaterialTile=layer.get("matTile"),templateTile=t.get("tilingMultiplier"),sourceTotalLayers=len(spec["layers"]),textures=textures,sourceTint=tint,selectedAppearance=default["name"]["$value"],selectedMaterial=selected)
def export_texture(source,target):
    if target.is_file() and target.stat().st_size>0:return
    root=STAGE/"native";root.mkdir(parents=True,exist_ok=True)
    # CLI exports basename into a flat folder. Separate channels to avoid collisions.
    out=root/"xbm_export"
    out.mkdir(parents=True,exist_ok=True)
    env=dict(os.environ,DOTNET_ROOT=str(TOOLS/"dotnet10"),DOTNET_ROOT_X64=str(TOOLS/"dotnet10"))
    p=subprocess.run([str(CLI),"export",str(xpath(source)),"-o",str(out),"--uext","png","-v","Quiet"],env=env,capture_output=True,text=True,errors="replace",timeout=70)
    result=out/(Path(source).stem+".png")
    if p.returncode!=0 or not result.is_file():raise RuntimeError("XBM->PNG failed: "+source+" "+p.stdout[-600:])
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_bytes(result.read_bytes())
def material_library(batch):
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    images={}
    recipes={}
    stage=STAGE/"native"
    for id,src,category,_ in batch:
        if category=="Hair":continue
        entry=next(x for x in source_entries() if Path(x["depotPath"]).stem==src)
        recipe=first_layer(entry["depotPath"],VARIATIONS.get(id,("", "", "", "default"))[3])
        recipes[id]=recipe
        m=ET.SubElement(root,"Material",name=id,shader="pbr.default")
        ET.SubElement(m,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        tex=ET.SubElement(m,"Textures")
        for chan,ref in recipe["textures"].items():
            repeat=float(recipe["sourceMaterialTile"] or 1)
            tint=recipe["sourceTint"] if chan=="base_color" else None
            signature=f"{ref}|{repeat:.7g}|{tint}"
            key="tex_"+hashlib.sha256(signature.encode()).hexdigest()[:20]
            filename=stage/"texture_png"/(key+".png")
            if key not in images:
                original=stage/"texture_png"/("source_"+hashlib.sha256(ref.encode()).hexdigest()[:20]+".png")
                export_texture(ref,original)
                if chan=="normal":
                    normal=stage/"texture_png"/(key+"_decoded.png")
                    mat.source_normal(original,normal)
                    mat.tile(normal,filename,1024,repeat)
                else:
                    mat.tile(original,filename,1024,repeat,tint)
                images[key]=(filename,chan!="base_color")
            ET.SubElement(tex,"Texture",slot=chan,ref=PREFIX+"/appearance.ytd@"+key)
        params=ET.SubElement(m,"Params")
        for name,typ,value in (("base_color","color","1,1,1,1"),("metallic","float","0"),("roughness","float","1")):
            ET.SubElement(params,"Param",name=name,type=typ,value=value)
    xml=stage/"appearance.ymat.xml"; ym=stage/"appearance.ymat";yt=stage/"appearance.ytd"
    stage.mkdir(parents=True,exist_ok=True)
    ET.indent(root)
    xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"])
    mat.run([mat.YMAT,"verify","--input",ym])
    cmd=[w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe","pack"]
    for key,(path,linear) in sorted(images.items()):cmd+=["--texture",key+"="+str(path)]
    for key,(path,linear) in sorted(images.items()):
        if linear:cmd+=["--linear-entry",key]
    cmd+=["--output",yt]
    mat.run(cmd,timeout=150)
    mat.run([w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe","validate","--input",yt])
    for p in (xml,ym,yt):mat.install(p,w.SH/PREFIX/p.name)
    return recipes
def main():
    manifest=json.loads((STAGE/"material_dependencies.json").read_text("utf8"))
    assert manifest["statistics"]["missingCount"]==0,"Material closure unresolved"
    entries=source_entries()
    assets={Path(x["depotPath"]).stem:x for x in entries}
    assert len(assets)==18
    recipes=material_library(ASSETS)
    cap_catalog=json.loads((w.SH/"characters/wardrobe/materials/mass_hair_caps_qa/catalog.json").read_text("utf8"))
    assert cap_catalog["schema"]=="northstar.cp77.hair.caps.v1"
    cap_refs={x["id"]:x["capMaterial"] for x in cap_catalog["caps"]}
    assert len(cap_refs)==3
    items=[]
    for ident,stem,category,rig_name in ASSETS:
        e=assets[stem]
        src=xpath(e["depotPath"])
        if sha(src)!=e["sourceSha256"]:raise ValueError("Source mismatch "+stem)
        original_glb=list((STAGE/"export").rglob(stem+".glb"))
        if not original_glb or len({sha(x) for x in original_glb})!=1:raise ValueError("GLB missing or divergent "+stem)
        original_glb.sort(key=lambda x:x.parent==STAGE/"export")
        glb=original_glb[0]
        if rig_name=="female_base":
            ref="characters/wardrobe/Hair/female_casual_02_hair.ydd"
            expected=71
        else:
            ref="characters/wardrobe/Head/male_coverage_head.ydd"
            expected=187
        basis,rig,_=w.read(ref)
        hd.RIG=w.SH/"characters/humanoid/skeletons"/(rig_name+".ymt")
        _,native,world=hd.target_skeleton(expected)
        if w.rig_signature(rig)!=w.rig_signature(hd.RIG.read_bytes()):
            raise ValueError("Reference skeleton not equal to target "+rig_name)
        meshes=hd.read_source_glb(glb,tuple(f"{ident}_{i}" for i in range(len(read_glb(glb)[0]["meshes"]))),native,world,
            extra_joint_mapper=male_extra_joint if rig_name.startswith("male") else None,
            bind_tolerance=.003)
        approx=recipes.get(ident)
        material=PREFIX+"/appearance.ymat@"+ident if approx else "characters/wardrobe/materials/hair_profiles/profiles.ymat@blonde_platinum"
        parts=[]
        for idx,mesh in enumerate(meshes):
            cap=cap_refs.get(ident) if category=="Hair" and idx==1 else None
            if category=="Hair" and idx>0 and cap is None:
                raise ValueError("Missing distinct RED4 cap source: "+ident)
            name_prefix=("cap_" if cap else dict(Hair="hair_",UpperBody="shirt_",Outerwear="jacket_",LowerBody="pants_",Footwear="boots_")[category])
            part=mesh_part(mesh,cap or material)
            parts.append((name_prefix+part[0],*part[1:]))
        item=w.emit(ident,category,parts,basis,rig,[e["depotPath"]],rig_id=rig_name,candidate=True,
            sourceMeshSha256=sha(src),sourceGlbSha256=sha(glb),sourceLOD="LOD1",
            originalVertexIndicesPreserved=True,originalUVPreserved=True,sourceSubmeshCount=len(meshes),
            originalExtraWeightsRetargeted=sum(mesh.notes["mapped_extra_weight_per_vertex"]*len(mesh.vertices) for mesh in meshes)/sum(len(mesh.vertices) for mesh in meshes),
            sourceJointCount=max(mesh.notes["source_joint_count"] for mesh in meshes),
            materialApproximation="RED4 original first MLSetup layer only; original multi-layer mask not reconstructed" if approx else "original shared blonde_platinum hair atlas; no cap reconstruction",
            materialSource=approx,
            originalCapMaterialRestored=ident in cap_refs,
            originalCapMaskRestored=ident in cap_refs,
            physicalCapRigid=ident in cap_refs,
            hairDynamicsPreserved=False if category=="Hair" else None,
            nativeVisualAccepted=False,sourceGame="Cyberpunk 2077")
        items.append(item)
        print("COOKED_QA",ident,item["vertices"],item["triangles"],flush=True)
    out=dict(schema="northstar.wardrobe.mass_import_qa.v1",items=items,profileCount=len(list(RAW.rglob("*.hp.json"))),
             visualCombinationApproval=False,fullRED4MaterialParity=False,originalHairDynamicsPreserved=False)
    w.save(PREFIX+"/import.json",(json.dumps(out,indent=2)+"\n").encode("utf8"))
    print("MASS_WARDROBE_QA_PASS",len(items))
if __name__=="__main__":main()
