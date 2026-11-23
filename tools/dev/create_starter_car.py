#!/usr/bin/env python3
"""Author NorthStar's original, distributable starter car meshes and rig.

No proprietary models, textures, or game files are read or required.
Repeatable NEF8/YDR and native YMAT generation for sharedAssets.
"""
from __future__ import annotations
import math
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.create_vehicle_lab_art import strict_native_ydr
from tools.dev.convert_rustsea_native import verify
from tools.pack_native_ymat import build_ymat

SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
MODELS=SHARED/"models/vehicles"
MATERIAL=SHARED/"materials/vehicles/scout_01.ymat"

def box(verts,indices,x0,x1,y0,y1,z0,z1):
    # Outward-facing triangles, with per-face normals and UV coordinates.
    corners=[
      ((x1,y0,z0),(x1,y0,z1),(x1,y1,z1),(x1,y1,z0)),
      ((x0,y0,z1),(x0,y0,z0),(x0,y1,z0),(x0,y1,z1)),
      ((x0,y1,z0),(x1,y1,z0),(x1,y1,z1),(x0,y1,z1)),
      ((x0,y0,z1),(x1,y0,z1),(x1,y0,z0),(x0,y0,z0)),
      ((x0,y0,z1),(x0,y1,z1),(x1,y1,z1),(x1,y0,z1)),
      ((x1,y0,z0),(x1,y1,z0),(x0,y1,z0),(x0,y0,z0)),
    ]
    normals=[(1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1)]
    for quad,normal in zip(corners,normals):
        start=len(verts)
        for point,uv in zip(quad,((0,0),(1,0),(1,1),(0,1))):
            verts.append((*point,*normal,*uv))
        indices.extend((start,start+1,start+2,start,start+2,start+3))

def car_body():
    v=[];i=[]
    # 4.2m unibody, hood, trunk and cabin. Front points along +Z.
    box(v,i,-.96,.96,-.38,.16,-2.08,2.08)
    box(v,i,-.78,.78,.16,.83,-.96,.67)
    box(v,i,-.83,.83,.16,.30,.66,1.92)
    box(v,i,-.83,.83,.16,.28,-1.92,-.94)
    box(v,i,-.97,.97,-.30,-.09,1.99,2.15)
    box(v,i,-.97,.97,-.30,-.09,-2.15,-1.99)
    # Visible recessed shoulder trim and front lighting geometry.
    box(v,i,-.79,-.49,.05,.14,2.1,2.18)
    box(v,i,.49,.79,.05,.14,2.1,2.18)
    box(v,i,-.72,.72,-.27,-.15,2.13,2.18)
    return v,i

def wheel():
    v=[];i=[];n=20;radius=.34;half=.13
    # Axle along +X; four dynamic instances remain Jolt wheel poses.
    for side,x in ((-1,-half),(1,half)):
        nx=float(side)
        center=len(v);v.append((x,0,0,nx,0,0,.5,.5))
        for j in range(n):
            a=2*math.pi*j/n
            v.append((x,radius*math.cos(a),radius*math.sin(a),
                      nx,0,0,(math.cos(a)+1)*.5,(math.sin(a)+1)*.5))
        for j in range(n):
            aa=center+1+j;bb=center+1+(j+1)%n
            i.extend((center,aa,bb) if side==1 else (center,bb,aa))
    for j in range(n):
        a=2*math.pi*j/n;b=2*math.pi*(j+1)/n
        start=len(v)
        for x,t,ang in ((-half,0,a),(half,1,a),(half,1,b),(-half,0,b)):
            v.append((x,radius*math.cos(ang),radius*math.sin(ang),
                      0,math.cos(ang),math.sin(ang),t,ang/(2*math.pi)))
        i.extend((start,start+1,start+2,start,start+2,start+3))
    return v,i

def material():
    root=ET.Element("YmatMaterialLibrary",version="2",
                    schema="northstarcpp.ymat.material_library.v2")
    for name,color,metal,rough in (
            ("scout_01_body","0.13,0.38,0.68,1","0.55","0.31"),
            ("scout_01_wheel","0.075,0.082,0.095,1","0.0","0.86")):
        item=ET.SubElement(root,"Material",name=name,shader="pbr.default")
        ET.SubElement(item,"Surface",blend="opaque",two_sided="false",
                      alpha_cutoff="0")
        ET.SubElement(item,"Textures")
        params=ET.SubElement(item,"Params")
        for key,typ,value in (("base_color","color",color),
                              ("normal_scale","float","1"),
                              ("roughness","float",rough),
                              ("metallic","float",metal)):
            ET.SubElement(params,"Param",name=key,type=typ,value=value)
        ext=ET.SubElement(item,"Extensions")
        ET.SubElement(ext,"Property",name="shading_model").text="pbr"
        ET.SubElement(ext,"Property",name="surface_domain").text="surface"
    ET.indent(root,space="  ")
    raw=(b'<?xml version="1.0" encoding="utf-8"?>\n'+
         ET.tostring(root,encoding="utf-8")+b"\n")
    MATERIAL.parent.mkdir(parents=True,exist_ok=True)
    MATERIAL.with_name(MATERIAL.name+".xml").write_bytes(raw)
    MATERIAL.write_bytes(build_ymat(raw))

def main():
    material()
    MODELS.mkdir(parents=True,exist_ok=True)
    for name,func in (("scout_01_body",car_body),("scout_01_wheel",wheel)):
        ref="materials/vehicles/scout_01.ymat@"+name
        vertices,indices=func()
        path=MODELS/(name+".ydr")
        path.write_bytes(strict_native_ydr(name,ref,vertices,indices))
        verify(path,ref)
        print(name,"vertices",len(vertices),"triangles",len(indices)//3,
              "bytes",path.stat().st_size)
if __name__=="__main__":main()
