#!/usr/bin/env python3
"""Pack selected ORIGINAL Cyberpunk 2077 XBM images into native NorthStar YTD/YMAT.

Only maps known original source maps to compatible PBR slots. RED multilayer
mask blending, colour tints and original material graphs are not reconstructed.
The same source concrete maps are reused on multiple meshes deliberately;
that is a fidelity approximation, not per-mesh material parity.
Do NOT publish/distribute generated game textures.
"""
from __future__ import annotations
import hashlib
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.create_vehicle_lab_art import build_ytd
from tools.pack_native_ymat import build_ymat

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
PNG=PROJECT/"cp77_benchmark_textures_png"
ASSETS=PROJECT/"assets"
MAPS={
 "concrete_diffuse":"concrete_new_dirty_01_300_d",
 "concrete_normal":"concrete_new_clean_01_300_n",
 "concrete_roughness":"concrete_new_dirty_01_300_r",
 "rough_diffuse":"concrete_rough_01_300_d",
 "rough_normal":"concrete_rough_damaged_01_300_n",
 "rough_roughness":"concrete_rough_01_300_r",
 "sign_diffuse":"el_coyote_cojo_bar_signage_a_d",
 "sign_emissive":"el_coyote_cojo_bar_signage_a_e",
 "sign_roughness":"el_coyote_cojo_bar_signage_a_r",
}

def mk_library():
    root=ET.Element("YmatMaterialLibrary",version="2",
                    schema="northstarcpp.ymat.material_library.v2")
    def material(name,texture=None,normal=None,rough_texture=None,emissive=None,
                 tint="1,1,1,1",rough="0.85",metal="0",glow="0,0,0,1"):
        item=ET.SubElement(root,"Material",name=name,shader="pbr.default")
        ET.SubElement(item,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        textures=ET.SubElement(item,"Textures")
        for slot,tex in (("base_color",texture),("normal",normal),
                         ("roughness",rough_texture),("emissive",emissive)):
            if tex:ET.SubElement(textures,"Texture",slot=slot,
                                 ref="textures/cp77_official.ytd@"+tex)
        params=ET.SubElement(item,"Params")
        for key,type_,value in (("base_color","color",tint),
                                ("roughness","float",rough),
                                ("metallic","float",metal),
                                ("emissive","color",glow)):
            ET.SubElement(params,"Param",name=key,type=type_,value=value)
    material("concrete","concrete_diffuse","concrete_normal","concrete_roughness",rough=".94")
    material("architecture","rough_diffuse","rough_normal","rough_roughness",rough=".89")
    material("metal",tint="0.64,0.66,0.71,1",rough=".42",metal=".70")
    material("signage",tint="0.59,0.27,0.27,1",rough=".43",metal=".11")
    # Original El Coyote sign maps must not be stamped onto unrelated signs.
    material("el_coyote_signage","sign_diffuse",rough_texture="sign_roughness",
             emissive="sign_emissive",rough=".36",glow="1,1,1,1")
    # Semantic material classes used by submesh-preserving YDR import.
    # Until a complete RED4 .mi/.mlsetup/.mlmask translation exists, these
    # are deliberately documented as approximations rather than original maps.
    material("glass",tint="0.34,0.45,0.51,0.42",rough=".09",metal=".06")
    material("emissive",tint="0.76,0.77,0.84,1",rough=".35",
             glow="2.4,2.4,2.8,1")
    material("wood",tint="0.45,0.32,0.21,1",rough=".72")
    material("plastic",tint="0.53,0.51,0.49,1",rough=".62")
    material("decal",tint="0.73,0.71,0.68,1",rough=".85")
    material("props",tint="0.61,0.58,0.51,1",rough=".82",metal=".04")
    ET.indent(root,space="  ")
    raw=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")+b"\n"
    return raw

def build():
    wanted=[(key,PNG/(stem+".png")) for key,stem in MAPS.items()]
    missing=[str(path) for _,path in wanted if not path.is_file()]
    if missing:raise FileNotFoundError("Missing original game texture exports: "+str(missing))
    target=ASSETS/"textures/cp77_official.ytd"
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_bytes(build_ytd(wanted))
    xml=mk_library()
    mat=ASSETS/"materials/cp77_official.ymat"
    mat.parent.mkdir(parents=True,exist_ok=True)
    mat.write_bytes(build_ymat(xml))
    (mat.with_suffix(".ymat.xml")).write_bytes(xml)
    # Keep the richer thirteen-sector El Coyote project material contract in
    # sync with this source-XBM library (five canonical material group names).
    benchmark_material=ASSETS/"materials/cp77_benchmark.ymat"
    benchmark_material.write_bytes(build_ymat(xml))
    benchmark_material.with_suffix(".ymat.xml").write_bytes(xml)
    info={"schema":"northstar.cp77.source-materials.v1","texture_count":len(wanted),
          "source_xbm_to_ytd":{key:{"source_png":str(path.relative_to(PROJECT)).replace("\\","/"),
                                      "sha256":hashlib.sha256(path.read_bytes()).hexdigest()}
                                for key,path in wanted},
          "ytd_bytes":target.stat().st_size,"ymat_bytes":mat.stat().st_size,
          "provenance":"REDengine original .xbm from installed Cyberpunk 2077",
          "fidelity":"PARTIAL: grouped PBR reinterpretation, NOT all original multilayered mesh materials"}
    (PROJECT/"official_benchmark_texture_manifest.json").write_text(
        json.dumps(info,indent=2)+"\n",encoding="utf-8")
    return info

if __name__=="__main__":
    print(json.dumps(build(),indent=2))
