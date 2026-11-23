#!/usr/bin/env python3
"""Cook UE-exported static-mesh FBX into NorthStar YDR, preserving original geometry.

FBX -> glTF 2.0 is performed by FBX2glTF (installed in NorthStar toolbelt).
Selects render LOD0 only and excludes collision UCX/UBX/USP meshes; bakes glTF
node transforms, including the Unreal coordinate-conversion root rotation.
Source UE material identities are recorded but intentionally not fabricated.
All unmapped material slots use a clearly named neutral diagnostic YMAT.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
MIGRATION=PROJECT/"migration"
SOURCE=MIGRATION/"exports"/"geometry"/"StaticMesh"
INTERMEDIATE=MIGRATION/"exports"/"gltf"/"StaticMesh"
DESTINATION=PROJECT/"assets"/"models"/"unreal"
REPORT=MIGRATION/"native_static_meshes.json"
MATERIAL="materials/unreal/import_unresolved.ymat@unresolved"
FBX2GLTF=Path(r"C:\Users\Kayla\Documents\NorthStar\Tools\toolbelt\third_party\fbx2gltf\bin\FBX2glTF.exe")

from tools.dev.cp77_glb_to_ydr import glb_data,extract_accessor
from tools.dev.create_vehicle_lab_art import strict_native_ydr
from tools.dev.convert_rustsea_native import verify
from tools.pack_native_ymat import build_ymat

def write_once(path:Path,body:bytes):
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists() and path.read_bytes()!=body:
        raise FileExistsError("Existing asset differs: "+str(path))
    if not path.exists():
        with path.open("xb") as output:output.write(body)

def diagnostic_material():
    root=ET.Element("YmatMaterialLibrary",version="2",
                    schema="northstarcpp.ymat.material_library.v2")
    m=ET.SubElement(root,"Material",name="unresolved",shader="pbr.default")
    ET.SubElement(m,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
    ET.SubElement(m,"Textures")
    params=ET.SubElement(m,"Params")
    for key,kind,value in (("base_color","color","0.65,0.67,0.70,1"),
                           ("roughness","float","0.8"),
                           ("metallic","float","0")):
        ET.SubElement(params,"Param",name=key,type=kind,value=value)
    extensions=ET.SubElement(m,"Extensions")
    ET.SubElement(extensions,"Property",name="shading_model").text="pbr"
    ET.SubElement(extensions,"Property",name="surface_domain").text="surface"
    ET.indent(root,space="  ")
    raw=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")+b"\n"
    write_once(MIGRATION/"unresolved.ymat.xml",raw)
    write_once(PROJECT/"assets"/MATERIAL.split("@")[0],build_ymat(raw))

def rotate(q,v):
    # glTF quaternion (x,y,z,w)
    x,y,z,w=q; a,b,c=v
    tx=2*(y*c-z*b);ty=2*(z*a-x*c);tz=2*(x*b-y*a)
    return (a+w*tx+(y*tz-z*ty),
            b+w*ty+(z*tx-x*tz),
            c+w*tz+(x*ty-y*tx))

def transform(node,point,normal=False):
    if "matrix" in node:
        mat=node["matrix"]
        if len(mat)!=16:raise ValueError("Invalid GLB transform matrix")
        x,y,z=point
        return (mat[0]*x+mat[4]*y+mat[8]*z+(0 if normal else mat[12]),
                mat[1]*x+mat[5]*y+mat[9]*z+(0 if normal else mat[13]),
                mat[2]*x+mat[6]*y+mat[10]*z+(0 if normal else mat[14]))
    scale=node.get("scale",[1.,1.,1.])
    q=node.get("rotation",[0.,0.,0.,1.])
    move=node.get("translation",[0.,0.,0.])
    if any(v==0 for v in scale):raise ValueError("Degenerate node scale")
    v=tuple(a/s if normal else a*s for a,s in zip(point,scale))
    v=rotate(q,v)
    return v if normal else tuple(a+b for a,b in zip(v,move))

def glb_geometry(glb:Path):
    data,binary=glb_data(glb)
    nodes=data.get("nodes",[])
    mesh_defs=data.get("meshes",[])
    seen=set()
    vertices=[]
    triangles=[]
    selection=[]
    source_materials=set()
    other_lods=0
    collisions=0
    def visit(index,ancestors):
        nonlocal other_lods,collisions
        if index in seen:raise ValueError("GLB instancing/cycles need per-node handling")
        seen.add(index)
        node=nodes[index]
        name=node.get("name","")
        collision=bool(re.search(r"(?:^|/)(UCX_|UBX_|USP_|UCP_)",name,re.I))
        lod=re.search(r"_LOD(\d+)",name,re.I)
        if "mesh" in node:
            if collision:
                collisions+=1
            elif lod and int(lod.group(1))!=0:
                other_lods+=1
            else:
                mesh=mesh_defs[node["mesh"]]
                for primitive in mesh.get("primitives",[]):
                    if primitive.get("mode",4)!=4:
                        raise ValueError("Only triangles supported")
                    attributes=primitive["attributes"]
                    positions=extract_accessor(data,binary,attributes["POSITION"])
                    normals=(extract_accessor(data,binary,attributes["NORMAL"])
                             if "NORMAL" in attributes else [(0.,1.,0.)]*len(positions))
                    texcoords=(extract_accessor(data,binary,attributes["TEXCOORD_0"])
                               if "TEXCOORD_0" in attributes else [(0.,0.)]*len(positions))
                    if len(positions)!=len(normals) or len(positions)!=len(texcoords):
                        raise ValueError("GLB vertex attributes mismatch")
                    base=len(vertices)
                    for p,n,uv in zip(positions,normals,texcoords):
                        for t in [node,*ancestors]:
                            p=transform(t,p)
                            n=transform(t,n,normal=True)
                        norm=math.sqrt(sum(value*value for value in n))
                        if norm<1e-10:raise ValueError("Degenerate vertex normal")
                        values=(*p,*(a/norm for a in n),*uv[:2])
                        if not all(math.isfinite(value) and abs(value)<1e8 for value in values):
                            raise ValueError("Unbounded GLB vertex")
                        vertices.append(values)
                    local=(list(range(len(positions))) if "indices" not in primitive
                           else [int(row[0]) for row in extract_accessor(
                               data,binary,primitive["indices"])])
                    if len(local)%3 or any(i<0 or i>=len(positions) for i in local):
                        raise ValueError("Invalid GLB indices")
                    triangles.extend(base+i for i in local)
                    mi=primitive.get("material")
                    if mi is not None and 0<=mi<len(data.get("materials",[])):
                        source_materials.add(data["materials"][mi].get("name","(unnamed)"))
                    selection.append({"node":name,"mesh":mesh.get("name",""),
                                      "vertices":len(positions),"triangles":len(local)//3,
                                      "source_material":data["materials"][mi].get("name","")
                                      if mi is not None and 0<=mi<len(data.get("materials",[])) else ""})
        for child in node.get("children",[]):
            visit(child,[node,*ancestors])
    for scene in data.get("scenes",[]):
        for index in scene.get("nodes",[]):
            visit(index,[])
    if not vertices or not triangles:raise ValueError("No LOD0 renderable geometry")
    return vertices,triangles,selection,sorted(source_materials),other_lods,collisions

def cook_one(fbx:Path):
    rel=fbx.relative_to(SOURCE)
    stem=rel.stem
    glb=(INTERMEDIATE/rel).with_suffix(".glb")
    glb.parent.mkdir(parents=True,exist_ok=True)
    if not glb.is_file():
        if not FBX2GLTF.is_file():raise FileNotFoundError(FBX2GLTF)
        command=[str(FBX2GLTF),"-i",str(fbx),"-o",str(glb.with_suffix("")),"-b"]
        proc=subprocess.run(command,capture_output=True,text=True,errors="replace",timeout=30)
        if proc.returncode or not glb.is_file():
            raise RuntimeError("FBX to glTF failed: "+proc.stdout[-400:]+proc.stderr[-400:])
    vertices,indices,parts,mats,lods,collisions=glb_geometry(glb)
    target=(DESTINATION/rel).with_suffix(".ydr")
    native=strict_native_ydr(stem,MATERIAL,vertices,indices)
    write_once(target,native)
    verify(target,MATERIAL)
    return {
        "source_fbx":fbx.relative_to(MIGRATION).as_posix(),
        "source_fbx_sha256":hashlib.sha256(fbx.read_bytes()).hexdigest(),
        "glb":glb.relative_to(MIGRATION).as_posix(),
        "native_asset":target.relative_to(PROJECT/"assets").as_posix(),
        "native_sha256":hashlib.sha256(native).hexdigest(),
        "material_binding":MATERIAL,
        "material_fidelity":"UNRESOLVED diagnostic neutral shader, original slots retained in source_materials",
        "source_materials":mats,
        "lod0_sections":parts,
        "ignored_other_lods":lods,
        "ignored_collision_nodes":collisions,
        "vertices":len(vertices),"triangles":len(indices)//3
    }

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--limit",type=int,default=100)
    options=parser.parse_args()
    diagnostic_material()
    files=sorted(SOURCE.rglob("*.fbx"))
    previous=(json.loads(REPORT.read_text("utf-8")) if REPORT.is_file()
              else {"schema":"northstar.actionrpg.static_meshes.v1","models":{}})
    for file in files[:options.limit]:
        relative=file.relative_to(SOURCE).as_posix()
        try:
            value=cook_one(file)
            value["status"]="cooked_ytd_independent_ydr"
        except Exception as exc:
            value={"status":"failed","reason":str(exc)[:600]}
        previous["models"][relative]=value
        REPORT.write_text(json.dumps(previous,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    statuses={}
    for data in previous["models"].values():
        statuses[data["status"]]=statuses.get(data["status"],0)+1
    print(json.dumps({"total_original_fbx":len(files),"processed":len(previous["models"]),
                      "status":statuses,"report":str(REPORT)},ensure_ascii=False,indent=2))

if __name__=="__main__":
    main()
