#!/usr/bin/env python3
"""Import the ACTUAL GTA V traffic-light fragment geometry and textures into
NorthStar NEF8/YDR/NETD/YMAT for the private VehicleSystemsTest project.

This script requires only the owner's locally extracted Rockstar game files.
It never downloads GTA assets, modifies the game install, or stages git files.
Export source YFT -> OBJ with the local RPFView CLI (see project README).
"""
from __future__ import annotations
from collections import defaultdict
from pathlib import Path
import hashlib
import json
import math
import re
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.create_vehicle_lab_art import ART,GTA,build_ytd,strict_native_ydr
from tools.dev.convert_rustsea_native import verify
from tools.pack_native_ymat import build_ymat

OBJROOT=GTA/"original_traffic_models"
TEXDIR=GTA/"original_traffic_textures"
TEX02=GTA/"original_traffic_textures_02a"
OUTMODEL=ART/"models/vehicle_lab"
OUTTEXTURE=ART/"textures/vehicle_lab"
OUTMATERIAL=ART/"materials"
SOURCE_YFTS=GTA/"extracted/levels/gta5/props/roadside/v_traffic_lights.rpf"
DIFFUSE_01=[
    "prop_traffic_01a", "prop_streetlight_head",
    "prop_streetlight_headprop_base_white_full",
    "prop_streetlight_headprop_streetlight_head",
    "prop_streetlight_head", "prop_traffic_01a",
    "prop_traffic_01_lodprop_traffic_01_lod_a"]
DIFFUSE_02=["prop_remove","prop_traffic_02_lod1"]

def parse_obj(path:Path):
    vertices=[];uvs=[];normals=[]
    groups=defaultdict(lambda:{"vertices":[],"indices":[],"refs":{}})
    active=None
    for raw in path.open("r",encoding="utf8",errors="replace"):
        if not raw or raw[0]=="#":continue
        kind,_,rest=raw.partition(" ")
        fields=rest.split()
        if kind=="v":
            vertices.append(tuple(float(x) for x in fields[:3]))
        elif kind=="vt":
            uvs.append(tuple(float(x) for x in fields[:2]))
        elif kind=="vn":
            normals.append(tuple(float(x) for x in fields[:3]))
        elif kind=="usemtl":
            active=rest.strip()
        elif kind=="f":
            if active is None:raise ValueError("OBJ face before material")
            g=groups[active]
            polygon=[]
            for v in fields:
                parts=v.split("/")
                def objindex(i,n):
                    idx=int(i)
                    if idx==0:raise ValueError("Invalid zero OBJ index")
                    result=idx-1 if idx>0 else n+idx
                    if not 0<=result<n:raise ValueError("Out of bounds OBJ index")
                    return result
                vid=objindex(parts[0],len(vertices))
                tid=objindex(parts[1],len(uvs)) if len(parts)>1 and parts[1] else None
                nid=objindex(parts[2],len(normals)) if len(parts)>2 and parts[2] else None
                key=(vid,tid,nid)
                index=g["refs"].get(key)
                if index is None:
                    x,y,z=vertices[vid]
                    nx,ny,nz=normals[nid] if nid is not None else (0,1,0)
                    u,v=uvs[tid] if tid is not None else (0,0)
                    if not all(map(math.isfinite,(x,y,z,nx,ny,nz,u,v))):
                        raise ValueError("Non-finite GTA original mesh")
                    index=len(g["vertices"])
                    g["refs"][key]=index
                    g["vertices"].append((x,y,z,nx,ny,nz,u,v))
                polygon.append(index)
            for i in range(1,len(polygon)-1):
                g["indices"].extend([polygon[0],polygon[i],polygon[i+1]])
    if not groups:raise RuntimeError("Export contained no original GTA triangles")
    return groups

def texture_dict():
    sources=[]
    for p in sorted(TEXDIR.glob("*.png")):
        sources.append((p.stem.lower(),p))
    for p in sorted(TEX02.glob("*.png")):
        if p.stem.lower() not in {n for n,_ in sources}:
            sources.append((p.stem.lower(),p))
    if len(sources)<12:
        raise FileNotFoundError("Missing embedded GTA textures; extract source YFT/YTD first")
    return sources

def author_materials(parts,sources):
    root=ET.Element("YmatMaterialLibrary",version="2",
                    schema="northstarcpp.ymat.material_library.v2")
    available={n for n,p in sources}
    for part in parts:
        mat=ET.SubElement(root,"Material",name=part["material"],shader="pbr.default")
        ET.SubElement(mat,"Surface",blend="opaque",two_sided="false",
                      alpha_cutoff="0")
        tex=ET.SubElement(mat,"Textures")
        if part["texture"] in available:
            ET.SubElement(tex,"Texture",slot="base_color",
                          ref="textures/vehicle_lab/original_traffic.ytd@"+part["texture"])
        params=ET.SubElement(mat,"Params")
        for name,kind,value in (("base_color","color","1,1,1,1"),
                                ("normal_scale","float","1"),
                                ("roughness","float","0.54"),
                                ("metallic","float","0.24")):
            ET.SubElement(params,"Param",name=name,type=kind,value=value)
        if "emissive" in part:
            ET.SubElement(params,"Param",name="emissive",type="color",
                          value=part["emissive"])
            ET.SubElement(params,"Param",name="emissive_strength",
                          type="float",value="5.0")
        ext=ET.SubElement(mat,"Extensions")
        ET.SubElement(ext,"Property",name="shading_model").text="pbr"
        ET.SubElement(ext,"Property",name="surface_domain").text="surface"
    ET.indent(root,space="  ")
    xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8",xml_declaration=False)+b"\n"
    path=OUTMATERIAL/"original_traffic.ymat"
    path.parent.mkdir(parents=True,exist_ok=True)
    path.with_name("original_traffic.ymat.xml").write_bytes(xml)
    path.write_bytes(build_ymat(xml))

def source_lens_geometry(source_name,groups):
    # Each original GTA V fragment contains EXACTLY three 24-triangle front
    # lens discs at Z=0.585, centred around Y=6.47/6.08/5.70.
    # Preserve GTA triangle topology and UV, offset 8mm to prevent z-fighting.
    # This is not a procedurally recreated circle or a replacement traffic head.
    group=groups["00_spec" if source_name=="prop_traffic_01a" else "00_default"]
    vertices=group["vertices"]
    indices=group["indices"]
    centers={"red":6.47,"yellow":6.08,"green":5.70}
    result={color:{"vertices":[],"indices":[],"refs":{}} for color in centers}
    for i in range(0,len(indices),3):
        tri=indices[i:i+3]
        points=[vertices[j] for j in tri]
        if not all(x<-4.5 and abs(z-.585)<.016 and 5.4<y<6.8
                   for x,y,z,*_ in points):
            continue
        y=sum(point[1] for point in points)/3
        color=min(centers,key=lambda k:abs(y-centers[k]))
        target=result[color]
        for j in tri:
            if j not in target["refs"]:
                target["refs"][j]=len(target["vertices"])
                vx,vy,vz,nx,ny,nz,u,v=vertices[j]
                target["vertices"].append((vx,vy,vz+.008,nx,ny,nz,u,v))
            target["indices"].append(target["refs"][j])
    if any(len(entry["indices"])!=72 for entry in result.values()):
        raise ValueError("GTA signal lens source geometry changed: "+source_name)
    return result

def main():
    parts=[]; lens_parts=[]; stats={}
    for name,diffuses in [("prop_traffic_01a",DIFFUSE_01),
                           ("prop_traffic_02a",DIFFUSE_02)]:
        origin=SOURCE_YFTS/(name+".yft")
        if not origin.is_file():raise FileNotFoundError(origin)
        candidates=list(OBJROOT.rglob(name+".yft.obj"))
        if len(candidates)!=1:raise RuntimeError("Ambiguous/missing RPFView OBJ "+name)
        groups=parse_obj(candidates[0])
        used=[]
        for material,geo in sorted(groups.items()):
            label=re.sub(r"[^a-z0-9_]","_",material.lower())
            number=int(material.split("_",1)[0]) if material[:2].isdigit() else 0
            diffuse=diffuses[number] if number<len(diffuses) else diffuses[0]
            newname=name+"_"+label
            matname=newname
            vertices,indices=geo["vertices"],geo["indices"]
            if not indices or len(vertices)>200000 or len(indices)>600000:
                raise ValueError("Bad GTA fragment mesh dimensions")
            path=OUTMODEL/(newname+".ydr")
            path.parent.mkdir(parents=True,exist_ok=True)
            ref="materials/original_traffic.ymat@"+matname
            path.write_bytes(strict_native_ydr(newname,ref,vertices,indices))
            checked=verify(path,ref)
            parts.append({"source":name,"material":matname,"texture":diffuse,
                          "asset":"models/vehicle_lab/"+newname+".ydr",
                          "triangles":len(indices)//3,
                          "vertex_count":len(vertices),
                          "sha256":hashlib.sha256(path.read_bytes()).hexdigest()})
            used.append(newname)
        lamp_colors={
            "red":"1.0,0.035,0.025,1",
            "yellow":"1.0,0.62,0.012,1",
            "green":"0.018,1.0,0.075,1"}
        for color,data in source_lens_geometry(name,groups).items():
            matname=name+"_emissive_"+color
            path=OUTMODEL/(matname+".ydr")
            ref="materials/original_traffic.ymat@"+matname
            path.write_bytes(strict_native_ydr(
                matname,ref,data["vertices"],data["indices"]))
            verify(path,ref)
            lens_parts.append({
                "source":name,"color":color,"material":matname,
                "texture":None,"emissive":lamp_colors[color],
                "asset":"models/vehicle_lab/"+matname+".ydr",
                "triangles":len(data["indices"])//3})
        stats[name]={"source_sha256":hashlib.sha256(origin.read_bytes()).hexdigest(),
                     "parts":used,
                     "triangles":sum(p["triangles"] for p in parts if p["source"]==name)}
    texsources=texture_dict()
    OUTTEXTURE.mkdir(parents=True,exist_ok=True)
    ytd=OUTTEXTURE/"original_traffic.ytd"
    ytd.write_bytes(build_ytd(texsources))
    author_materials(parts+lens_parts,texsources)
    manifest={"origin":"C:/Games/Grand Theft Auto V; x64h.rpf/levels/gta5/props/roadside/v_traffic_lights.rpf",
              "pipeline":"RPFView CLI YFT->OBJ (Y-up) -> NorthStar native NEF8/YDR, Rockstar YTD->PNG->NETD/YTD",
              "sources":stats,"textures":[name for name,p in texsources],
              "parts":parts,"emissive_lenses":lens_parts,
              "license":"Rockstar local game files; no redistribution or git staging"}
    mp=ART/"original_traffic_import_manifest.json"
    mp.write_text(json.dumps(manifest,indent=2)+"\n",encoding="utf8")
    print(json.dumps({"status":"ok",
        "original_geo_triangles":sum(x["triangles"] for x in parts),
        "original_models":len(stats),"material_meshes":len(parts),
        "textures":len(texsources),"emissive_lens_meshes":len(lens_parts),
        "entries":stats},indent=2))

if __name__=="__main__":main()
