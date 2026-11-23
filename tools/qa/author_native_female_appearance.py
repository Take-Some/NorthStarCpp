#!/usr/bin/env python3
"""NorthStar-authored female urban NPC PBR appearance (not original game textures)."""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
import zlib

ROOT=Path(__file__).resolve().parents[2]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
BASE=SHARED/"characters/humanoid/variants/female_urban_01"
PREFIX="characters/humanoid/variants/female_urban_01"
PACKERS=ROOT.parent/"Tools"
COLORS={
    "skin":((206,156,140),.82,.0),
    "jacket":((52,67,77),.75,.03),
    "pants":((49,60,73),.87,.0),
    "boots":((35,37,42),.63,.05),
}

def chunk(kind,body):
    return struct.pack(">I",len(body))+kind+body+struct.pack(">I",zlib.crc32(kind+body)&0xffffffff)

def png_rgb(width,height,pixels):
    if len(pixels)!=width*height*3:raise ValueError("Bad pixel payload")
    scan=b"".join(b"\x00"+pixels[y*width*3:(y+1)*width*3] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,2,0,0,0))
            +chunk(b"IDAT",zlib.compress(scan,8))+chunk(b"IEND",b""))

def texture(role,size=256):
    base=COLORS[role][0]
    out=bytearray()
    # Deterministic, tileable small-scale procedural detail: not extracted game textures.
    offset={"skin":13,"jacket":39,"pants":67,"boots":91}[role]
    for y in range(size):
        for x in range(size):
            seed=(x*1664525+y*1013904223+offset*2654435761)&0xffffffff
            seed^=(seed>>13)
            grain=((seed*22695477+1)&0xffffffff)%13-6
            weave=0
            if role=="jacket":
                weave=(3 if x%5<2 else -2)+(2 if y%6<2 else -1)
            elif role=="pants":
                weave=(4 if (x+y)%7==0 else -1)+(2 if (x-y)%11==0 else 0)
            elif role=="boots":
                weave=(2 if x%41==0 or y%41==0 else 0)
            else:
                weave=2 if seed%3271<2 else 0
            v=grain+weave
            out.extend(max(0,min(255,int(c+v))) for c in base)
    return png_rgb(size,size,bytes(out))

def material_xml():
    root=ET.Element("YmatMaterialLibrary",version="2",
                    schema="northstarcpp.ymat.material_library.v2")
    for role,(_,rough,metal) in COLORS.items():
        m=ET.SubElement(root,"Material",name=role,shader="pbr.default")
        ET.SubElement(m,"Surface",blend="opaque",two_sided="true",alpha_cutoff="0")
        textures=ET.SubElement(m,"Textures")
        ET.SubElement(textures,"Texture",slot="base_color",
                      ref=f"{PREFIX}/textures/urban.ytd@{role}")
        params=ET.SubElement(m,"Params")
        ET.SubElement(params,"Param",name="base_color",type="color",value="1,1,1,1")
        ET.SubElement(params,"Param",name="roughness",type="float",value=f"{rough:.3f}")
        ET.SubElement(params,"Param",name="metallic",type="float",value=f"{metal:.3f}")
    return ET.tostring(root,encoding="utf-8",xml_declaration=True)

def run_packer(exe,source,out):
    cmd=[str(PACKERS/exe),"pack","--input",str(source),"--output",str(out),"--force"]
    if exe.startswith("northstar-ytd"):cmd.append("--mips")
    result=subprocess.run(cmd,capture_output=True,text=True,timeout=90,encoding="utf-8",errors="replace")
    if result.returncode:
        raise RuntimeError(exe+" packing failed: "+result.stderr+" "+result.stdout)
    check=subprocess.run([str(PACKERS/exe),"verify","--input",str(out)],
                         capture_output=True,text=True,timeout=90,encoding="utf-8",errors="replace")
    if check.returncode:
        raise RuntimeError(exe+" verification failed: "+check.stderr+" "+check.stdout)
    return check.stdout.strip()

def generate(apply):
    sources=BASE/"source/textures"
    material_src=BASE/"materials/urban.ymat.xml"
    if apply:
        sources.mkdir(parents=True,exist_ok=True)
        material_src.parent.mkdir(parents=True,exist_ok=True)
        for role in COLORS:
            p=sources/(role+".png")
            blob=texture(role)
            if p.exists() and p.read_bytes()!=blob:
                raise FileExistsError("Texture has been edited: "+str(p))
            if not p.exists():p.write_bytes(blob)
        xml=material_xml()
        if material_src.exists() and material_src.read_bytes()!=xml:
            raise FileExistsError("Material source has been edited: "+str(material_src))
        if not material_src.exists():material_src.write_bytes(xml)
        tex_path=BASE/"textures/urban.ytd"
        tex_path.parent.mkdir(parents=True,exist_ok=True)
        mat_path=BASE/"materials/urban.ymat"
        texture_check=run_packer("northstar-ytd-packer.exe",sources,tex_path)
        material_check=run_packer("northstar-ymat-packer.exe",material_src,mat_path)
    else:
        texture_check=material_check="dry-run"
    summary={
        "schema":"northstar.female-urban-appearance.v1",
        "sources":"NorthStar-authored procedural maps (not source-game materials)",
        "textures":list(COLORS),
        "material_count":len(COLORS),
        "ymat":f"{PREFIX}/materials/urban.ymat",
        "ytd":f"{PREFIX}/textures/urban.ytd",
        "texture_validation":texture_check,
        "material_validation":material_check,
    }
    if apply:(BASE/"appearance_audit.json").write_text(json.dumps(summary,indent=2)+"\n",encoding="utf-8")
    return summary

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--apply",action="store_true")
    a=p.parse_args();print(json.dumps(generate(a.apply),ensure_ascii=False))
