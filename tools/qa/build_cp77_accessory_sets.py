#!/usr/bin/env python3
"""Build native source-backed wearable accessory sets for NorthStar's six slots.

All meshes come from the local original Cyberpunk 2077 installation.
The native 71-joint character skeleton, source UVs, weights, normal maps
and matching first RED4 MLSetup layer are preserved. Complete proprietary
multilayer shader parity remains a separate acceptance criterion.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,math,subprocess,sys
from pathlib import Path
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import build_female_urban_hd as hd
from tools.qa.build_native_female_character import read_glb
from tools.qa.build_cp77_distinct_hd_npcs import (
    SHARED,WORK,STAGE,MAGICK,YMAT,resolve_png,source_normal,tile,run,digest,install
)
YTD=ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
ACCESSORIES={
    "necklace_valentino":("i1_090_wa_full__jewlery_necklace_02",
                           "ml_i1_090_wa_full__jewlery"),
    "scarf_rogue":("i1_075_wa_neck__scarf_rogue",
                   "ml_i1_075_wa_neck__scarf_rogue"),
    "goggles_nomad":("i1_020_pwa_neck__goggles",
                     "ml_i1_020_wa_neck__goggles"),
    "cap_player":("h1_002_pwa_hat__headcap",
                  "ml_h1_002_ma_hat__headcap"),
}
SETS={
    "necklace_gold":["necklace_valentino"],
    "scarf_denim":["scarf_rogue"],
    "goggles_nomad":["goggles_nomad"],
    "cap_urban":["cap_player"],
    "corporate_gold_cap":["necklace_valentino","cap_player"],
    "street_scarf_goggles":["scarf_rogue","goggles_nomad"],
    "nomad_cap_goggles":["cap_player","goggles_nomad"],
    "punk_gold_goggles":["necklace_valentino","goggles_nomad"],
    "street_cap_scarf":["cap_player","scarf_rogue"],
    "nomad_full_gear":["cap_player","scarf_rogue","goggles_nomad"],
    "urban_gold_gear":["necklace_valentino","cap_player","goggles_nomad"],
}
def canonical_template(reference:str,library:dict):
    name=Path(reference.replace("\\","/")).name+".json"
    result=library.get(name)
    if not result:raise FileNotFoundError("Original accessory fabric template "+name)
    return result
def colorscale(layer:dict, template:dict):
    key=layer["colorScale"]
    m={v["n"]["$value"]:v["v"]["Elements"]
       for v in template.get("overrides",{}).get("colorScale",[])}
    if key not in m:raise ValueError("Missing original accessory tint "+str(key))
    color=tuple(float(v) for v in m[key])
    if len(color)!=3 or not all(math.isfinite(v) and 0<=v<=1 for v in color):
        raise ValueError("Invalid original colorScale")
    return color
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--set", action="append", choices=sorted(SETS), dest="selected")
    args=parser.parse_args()
    selected={key:SETS[key] for key in dict.fromkeys(args.selected or SETS)}
    inv=json.loads((WORK/"source_inventory.json").read_text("utf8"))["source_items"]
    source=json.loads((WORK/"source_material_dependencies.json").read_text("utf8"))["items"]
    setups=json.loads((WORK/"source_setup_layers.json").read_text("utf8"))
    templates={f.name:json.loads(f.read_text("utf8"))["Data"]["RootChunk"]
         for f in (WORK/"templates_json").rglob("*.mltemplate.json")}
    _,native,world=hd.target_skeleton()
    meshes={}
    profiles={}
    needed={tag for tags in selected.values() for tag in tags}
    for tag,(original,recipe) in ACCESSORIES.items():
        if tag not in needed:continue
        data=inv[tag]["glb"]
        if len(data)!=1:raise FileNotFoundError("Missing unique source accessory "+tag)
        glb=Path(data[0]["path"])
        if digest(glb)!=data[0]["sha256"]:raise ValueError("Source GLB hash mismatch")
        j,_=read_glb(glb)
        roles=tuple("accessory_"+tag+"_"+str(i) for i in range(len(j["meshes"])))
        meshes[tag]=hd.read_source_glb(glb,roles,native,world)
        if not all(len(mesh.vertices)>=25 for mesh in meshes[tag]):
            raise ValueError("Source accessory primitive is invalid: "+tag)
        head=source[original]["sections"]
        if not head or not head[0]["mlsetup"]:
            raise ValueError("Original accessory MLSetup absent: "+tag)
        layer=setups[recipe][0]
        original_template=canonical_template(layer["material"],templates)
        original_normal=next((v["normal"] for v in head if v.get("normal")),None)
        if not original_normal:raise FileNotFoundError("Original source normal "+tag)
        profiles[tag]={"mesh":original,"setup":recipe,"template":layer["material"],
            "normal":original_normal,"layer":layer,"template_data":original_template,
            "tint":colorscale(layer,original_template)}
    backup_prefix=(hd.PREFIX,hd.MATERIAL_BASE)
    shared_reports={}
    try:
        for set_name,tags in selected.items():
            prefix="characters/accessories/"+set_name
            hd.PREFIX=prefix
            hd.MATERIAL_BASE=prefix+"/materials/appearance.ymat@"
            local=STAGE/"accessories"/set_name
            imgdir=local/"textures"
            imgdir.mkdir(parents=True,exist_ok=True)
            all_mesh=[]
            images={}
            for tag in tags:
                for mesh in meshes[tag]:
                    all_mesh.append(copy.deepcopy(mesh))
                profile=profiles[tag]
                templ=profile["template_data"]
                layer=profile["layer"]
                for field,suffix,linear in [
                    ("colorTexture","albedo",False),
                    ("roughnessTexture","roughness",True),
                    ("metalnessTexture","metallic",True)]:
                    depot=templ.get(field,{}).get("DepotPath",{}).get("$value")
                    if not depot or depot.endswith(("\\black.xbm","\\white.xbm")):
                        continue
                    src=resolve_png(WORK/"template_texture_png",depot)
                    key=tag+"_"+suffix
                    dst=imgdir/(key+".png")
                    tile(src,dst,1024,float(layer["tile"]),
                         profile["tint"] if suffix=="albedo" else None)
                    images[key]=(dst,linear)
                raw_normal=resolve_png(WORK/"dependencies_textures_raw",profile["normal"])
                dst=imgdir/(tag+"_normal.png")
                source_normal(raw_normal,dst)
                images[tag+"_normal"]=(dst,True)
                if tag+"_albedo" not in images or tag+"_roughness" not in images:
                    raise ValueError("Original source PBR channels missing: "+tag)
            if len({x.name for x in all_mesh})!=len(all_mesh):
                raise ValueError("Accessory part/slot collision")
            binary,parts=hd.pack(all_mesh,model_name=set_name)
            if len(binary)<1000 or binary[:4]!=b"NEF8":
                raise ValueError("Native accessory YDD invalid")
            model=local/(set_name+".ydd")
            model.write_bytes(binary)
            library=ET.Element("YmatMaterialLibrary",{
                "version":"2","schema":"northstarcpp.ymat.material_library.v2"})
            for m in all_mesh:
                tag=next(k for k in tags if m.name.startswith("accessory_"+k+"_"))
                material=ET.SubElement(library,"Material",name=m.slot,
                                        shader="pbr.default")
                ET.SubElement(material,"Surface",blend="opaque",
                              two_sided="true",alpha_cutoff="0")
                textures=ET.SubElement(material,"Textures")
                for channel,suffix in [("base_color","albedo"),("normal","normal"),
                                        ("roughness","roughness"),
                                        ("metallic","metallic")]:
                    entry=tag+"_"+suffix
                    if entry not in images:continue
                    ET.SubElement(textures,"Texture",slot=channel,
                        ref=prefix+"/textures/appearance.ytd@"+entry)
                params=ET.SubElement(material,"Params")
                for pname,kind,value in [
                    ("base_color","color","1,1,1,1"),
                    ("roughness","float","0.55"),
                    ("metallic","float","0.82" if tag=="necklace_valentino" else "0")]:
                    ET.SubElement(params,"Param",name=pname,type=kind,value=value)
            ET.indent(library,space="  ")
            xml=local/"appearance.ymat.xml"
            xml.write_bytes(ET.tostring(library,encoding="utf8",xml_declaration=True))
            ymat=local/"appearance.ymat"
            run([YMAT,"pack","--input",str(xml),"--output",str(ymat),"--force"],
                timeout=55)
            run([YMAT,"verify","--input",str(ymat)],timeout=35)
            ytd=local/"appearance.ytd"
            cmd=[YTD,"pack"]
            for key,(file,_) in sorted(images.items()):
                cmd+=["--texture",key+"="+str(file)]
            for key,(_,linear) in sorted(images.items()):
                if linear:cmd+=["--linear-entry",key]
            cmd+=["--output",str(ytd)]
            run(cmd,timeout=115)
            run([YTD,"validate","--input",str(ytd)],timeout=45)
            dest=SHARED/prefix
            targets=[
                (model,dest/"models"/(set_name+".ydd")),
                (xml,dest/"materials/appearance.ymat.xml"),
                (ymat,dest/"materials/appearance.ymat"),
                (ytd,dest/"textures/appearance.ytd"),
                (SHARED/"characters/humanoid/variants/female_urban_01/models/female_urban_01.skeleton.ymt",
                  dest/"models"/(set_name+".skeleton.ymt"))]
            for src,target in targets:install(src,target)
            record={
               "schema":"northstar.character.accessory-set.v1",
               "name":set_name,"slot":"Accessories",
               "runtimeModel":prefix+"/models/"+set_name+".ydd",
               "sourceMeshes":[profiles[x]["mesh"] for x in tags],
               "materialLibrary":prefix+"/materials/appearance.ymat",
               "textureDictionary":prefix+"/textures/appearance.ytd",
               "nativeJointCount":71,
               "components":tags,
               "vertices":sum(len(x.vertices) for x in all_mesh),
               "triangles":sum(len(x.indices)//3 for x in all_mesh),
               "sections":len(all_mesh),
               "source_materials":{x:{
                    "setup":profiles[x]["setup"],
                    "original_template":profiles[x]["template"],
                    "normal":profiles[x]["normal"]} for x in tags},
               "first_RED4_material_layer":True,
               "full_mlmask_parity":False,
               "gpuVisualVerified":False,
               "files":{str(target.relative_to(SHARED)).replace("\\","/"):
                           hashlib.sha256(target.read_bytes()).hexdigest()
                        for _,target in targets}}
            (dest/"accessory.json").write_text(
                json.dumps(record,indent=2,ensure_ascii=False)+"\n","utf8")
            shared_reports[set_name]=record
            print("ACCESSORY_READY",set_name,record["vertices"],
                  "vertices",record["sections"],"sections",
                  len(images),"original textures",flush=True)
    finally:
        hd.PREFIX,hd.MATERIAL_BASE=backup_prefix
    catalog={"schema":"northstar.character.accessory.catalog.v1",
             "description":"Source-backed skinned accessories for shared 71-joint NorthStar humanoids",
             "sets":{key:{"model":item["runtimeModel"],
                           "components":item["components"]} for key,item in shared_reports.items()},
             "source_install_untouched":True}
    path=SHARED/"characters/accessories/catalog.json"
    path.parent.mkdir(parents=True,exist_ok=True)
    if args.selected and path.exists():
        previous=json.loads(path.read_text("utf8"))
        previous["sets"].update(catalog["sets"])
        catalog=previous
    path.write_text(json.dumps(catalog,indent=2,ensure_ascii=False)+"\n","utf8")
    report=WORK/"accessory_sets_report.json"
    if args.selected and report.exists():
        previous=json.loads(report.read_text("utf8"))
        previous.update(shared_reports)
        shared_reports=previous
    report.write_text(json.dumps(shared_reports,indent=2,ensure_ascii=False)+"\n","utf8")
    print("ACCESSORY_CATALOG",path,"COUNT",len(shared_reports),flush=True)
if __name__=="__main__":main()
