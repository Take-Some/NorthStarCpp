#!/usr/bin/env python3
"""Preserve original GLB submesh boundaries in a native NorthStar YDR ABI5.

The conventional CP77 import previously flattened every glTF primitive into
one part and assigned a single material. This preserves one independent
material reference per actual exported submesh/primitive, using explicit
source-to-RED-appearance mappings supplied by the caller.

Does not synthesize a missing mesh/texture or claim RED4 material fidelity.
"""
from __future__ import annotations
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import sys
import zlib
from blake3 import blake3
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.cp77_glb_to_ydr import glb_data,extract_accessor
from tools.dev.convert_rustsea_native import pack_nef8

def source_section_index(submesh, index):
    match = re.search(r"submesh_(\d+)", submesh, re.I)
    return int(match.group(1)) if match else index


def sanitize_name(value:str, fallback:str)->str:
    clean=re.sub("[^a-zA-Z0-9_.-]+","_",str(value)).strip("_")
    return (clean or fallback)[:80]

def material_sections(doc:dict, blob:bytes):
    sections=[]
    for mi,mesh in enumerate(doc.get("meshes",[])):
        mesh_name=mesh.get("name",f"mesh_{mi:03}")
        # Don't accidentally duplicate multiple LODs of one RED mesh. The
        # WolvenKit export normally emits LOD_1 only, but fail if ambiguous.
        for pi,prim in enumerate(mesh.get("primitives",[])):
            if prim.get("mode",4)!=4:
                raise ValueError("Unsupported non-triangle GLB mesh: "+mesh_name)
            a=prim["attributes"]
            pos=extract_accessor(doc,blob,a["POSITION"])
            normals=(extract_accessor(doc,blob,a["NORMAL"]) if "NORMAL" in a
                     else [(0.,1.,0.)]*len(pos))
            uv=(extract_accessor(doc,blob,a["TEXCOORD_0"]) if "TEXCOORD_0" in a
                else [(0.,0.)]*len(pos))
            if not(len(pos)==len(normals)==len(uv)):
                raise ValueError("Mismatched source vertex attribute counts")
            if len(pos)>200000:
                raise ValueError("Too many vertices in a source material section")
            verts=[tuple((*p[:3],*n[:3],*t[:2])) for p,n,t in zip(pos,normals,uv)]
            if not all(math.isfinite(v) for row in verts for v in row):
                raise ValueError("Invalid GLB source vertex")
            indices=([int(x[0]) for x in extract_accessor(doc,blob,prim["indices"])]
                     if "indices" in prim else list(range(len(verts))))
            if (not verts or not indices or len(indices)%3
                or len(indices)>600000 or any(x<0 or x>=len(verts) for x in indices)):
                raise ValueError("Invalid GLB topology")
            sections.append(dict(name=sanitize_name(
                mesh_name+(f"_p{pi:02d}" if len(mesh["primitives"])>1 else ""),
                f"section_{mi}_{pi}"),vertices=verts,indices=indices,
                mesh_name=mesh_name,source_material=prim.get("material")))
    if not 1<=len(sections)<=128:
        raise ValueError("Native YDR requires between 1 and 128 mesh parts")
    if sum(len(s["indices"])//3 for s in sections)>250000:
        raise ValueError("YDR exceeds per-drawable 250k triangle limit")
    return sections

def write_parts(path:Path, target:Path, resolve_material, *,
                strict:bool=True)->dict:
    doc,blob=glb_data(path)
    sections=material_sections(doc,blob)
    materials=[resolve_material(i,s["mesh_name"],s.get("source_material"))
               for i,s in enumerate(sections)]
    if any(not isinstance(x,str) or ".ymat@" not in x or not x.isascii() for x in materials):
        raise ValueError("Each submesh requires a valid native YMAT reference")
    drawable=sanitize_name(target.stem,"original_mesh")
    names=bytearray()
    def add_string(s:str)->int:
        s=s.encode("ascii")
        result=len(names)
        names.extend(s+b"\0")
        return result
    drawable_name_offset=add_string(drawable)
    offsets=[]
    for i,(section,material) in enumerate(zip(sections,materials)):
        offsets.append((add_string(sanitize_name(section["name"],f"part_{i}")),
                        add_string(material)))
    header=bytearray(120)
    strings_start=120
    geom_start=strings_start+len(names)
    struct.pack_into("<III",header,0,5,1,40)
    struct.pack_into("<QQQ",header,16,strings_start,len(names),geom_start)
    struct.pack_into("<I",header,40+8,drawable_name_offset)
    struct.pack_into("<I",header,40+16,len(sections))
    for axis in range(3):
        lo=min(v[axis] for p in sections for v in p["vertices"])
        hi=max(v[axis] for p in sections for v in p["vertices"])
        struct.pack_into("<f",header,40+36+axis*4,lo)
        struct.pack_into("<f",header,40+48+axis*4,hi)
    geom=bytearray(72)
    struct.pack_into("<II",geom,0,len(sections),1)
    for (name_off,mat_off),part in zip(offsets,sections):
        descriptor=bytearray(52)
        nv=len(part["vertices"]);ni=len(part["indices"])
        struct.pack_into("<IIII",descriptor,0,name_off,mat_off,nv,ni)
        struct.pack_into("<II",descriptor,40,1,48)
        geom.extend(descriptor)
        geom.extend(b"".join(struct.pack("<8f",*v) for v in part["vertices"]))
        geom.extend(bytes(48*nv))
        geom.extend(struct.pack("<"+str(ni)+"I",*part["indices"]))
    struct.pack_into("<QQ",header,40+64,geom_start,len(geom))
    target.parent.mkdir(parents=True,exist_ok=True)
    raw=pack_nef8(bytes(header)+bytes(names)+bytes(geom),2,1)
    target.write_bytes(raw)
    metadata=verify_parts(target,materials)
    metadata.update(source_glb_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                    original_sections=[{"name":s["name"],"mesh_name":s["mesh_name"],
                       "material":m,"triangles":len(s["indices"])//3}
                       for s,m in zip(sections,materials)])
    return metadata

def verify_parts(file:Path, expected_materials:list[str])->dict:
    src=file.read_bytes()
    if src[:4]!=b"NEF8":
        raise ValueError("Not a NEF8 YDR")
    raw=zlib.decompress(src[128:],-15)
    if blake3(raw).digest()!=src[64:96]:
        raise ValueError("Native YDR payload checksum mismatch")
    if struct.unpack_from("<III",raw,0)!=(5,1,40):
        raise ValueError("Unsupported YDR native ABI")
    strings,size,geometry=struct.unpack_from("<QQQ",raw,16)
    n,flags=struct.unpack_from("<II",raw,geometry)
    if n!=len(expected_materials) or flags!=1 or n>128:
        raise ValueError("Submesh count mismatch")
    start=geometry+72
    names=raw[strings:strings+size]
    total_vertices=total_triangles=0
    for i,expected in enumerate(expected_materials):
        if start+52>len(raw):raise ValueError("Incomplete native part descriptor")
        name_at,material_at,nv,ni=struct.unpack_from("<4I",raw,start)
        skin,stride=struct.unpack_from("<II",raw,start+40)
        if skin!=1 or stride!=48 or nv<=0 or nv>200000 or ni%3 or ni>600000:
            raise ValueError("Invalid native part")
        if name_at>=len(names) or material_at>=len(names):
            raise ValueError("Invalid part/material string offsets")
        end=names.find(b"\0",material_at)
        if end<0 or names[material_at:end].decode("ascii")!=expected:
            raise ValueError("Incorrect part material mapping")
        start+=52+80*nv+4*ni
        total_vertices+=nv;total_triangles+=ni//3
    if start!=len(raw):raise ValueError("Trailing native YDR geometry data")
    return {"vertices":total_vertices,"triangles":total_triangles,
            "parts":n,"sha256":hashlib.sha256(src).hexdigest()}
