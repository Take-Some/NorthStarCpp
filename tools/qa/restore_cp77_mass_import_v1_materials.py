#!/usr/bin/env python3
"""Restore immutable v1 first-batch material dictionary after versioned migration.

Rebuild from verified local source textures, and compare exact hashes against
the last accepted NorthStar asset registry before replacing any file.
"""
from pathlib import Path
import hashlib,json,xml.etree.ElementTree as ET
from tools.qa import cook_cp77_mass_wardrobe as imported
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa import cook_character_wardrobe as w
ROOT=imported.STAGE
PREFIX="characters/wardrobe/materials/mass_import_qa"
FIRST=imported.ASSETS[:8]
STAGE=ROOT/"native/restore_mass_import_v1"
REG=imported.w.ROOT/"out/build/asset-registry/northstar_shared.json"
PACKER=w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def main():
    old=json.loads(REG.read_text("utf8"))["assets"]
    STAGE.mkdir(parents=True,exist_ok=True)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    images={}
    entries={Path(x["depotPath"]).stem:x for x in imported.source_entries()}
    for id,stem,category,rig in FIRST:
        if category=="Hair":continue
        recipe=imported.first_layer(entries[stem]["depotPath"])
        m=ET.SubElement(root,"Material",name=id,shader="pbr.default")
        ET.SubElement(m,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        tex=ET.SubElement(m,"Textures")
        for channel,ref in recipe["textures"].items():
            key="tex_"+hashlib.sha256(ref.encode()).hexdigest()[:20]
            image=ROOT/"native/texture_png"/(key+".png")
            if not image.is_file():raise FileNotFoundError(image)
            images[key]=(image,channel!="base_color")
            ET.SubElement(tex,"Texture",slot=channel,ref=PREFIX+"/appearance.ytd@"+key)
        params=ET.SubElement(m,"Params")
        for name,typ,value in (("base_color","color","1,1,1,1"),("metallic","float","0"),("roughness","float","1")):
            ET.SubElement(params,"Param",name=name,type=typ,value=value)
    ET.indent(root)
    xml=STAGE/"appearance.ymat.xml"
    ym=STAGE/"appearance.ymat"
    yt=STAGE/"appearance.ytd"
    xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
    mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"])
    mat.run([mat.YMAT,"verify","--input",ym])
    cmd=[PACKER,"pack"]
    for key,(image,linear) in sorted(images.items()):
        cmd+=["--texture",key+"="+str(image)]
    for key,(image,linear) in sorted(images.items()):
        if linear:cmd+=["--linear-entry",key]
    mat.run(cmd+["--output",yt],timeout=140)
    mat.run([PACKER,"validate","--input",yt])
    for file in (ym,yt):
        name=PREFIX+"/"+file.name
        desired=old[name]["sha256"]
        if sha(file)!=desired:
            raise ValueError("Immutable v1 asset hash mismatch: "+name+
                             " actual "+sha(file)+" expected "+desired)
    for file in (xml,ym,yt):
        mat.install(file,w.SH/PREFIX/file.name)
    print("RESTORE_V1_IDENTITY_PASS",[(x.name,x.stat().st_size) for x in (ym,yt)])
if __name__=="__main__":main()
