#!/usr/bin/env python3
"""Rebuild ActionRPG YDR with original submesh/material-slot identities.

Uses Unreal Editor MaterialInstance metadata and authentic FBX render LOD0.
Backs up originally cooked meshes before replacing with multi-part YDR.
Per-instance material overrides produce separately addressable native YDR
variants; all references retain exact UE source identity in migration report.
"""
from __future__ import annotations
from collections import Counter,defaultdict
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
MIGRATION=PROJECT/"migration"
MODEL_ROOT=PROJECT/"assets"/"models"/"unreal"
REPORT=MIGRATION/"rebound_static_materials.json"
MATERIAL_LIBRARY=MIGRATION/"native_source_materials.json"
GEOMETRY_LIBRARY=MIGRATION/"native_static_meshes.json"

from tools.cook_actionrpg_static_meshes import glb_geometry
from tools.dev.convert_rustsea_native import pack_nef8
from tools.dev.cp77_glb_parts_to_ydr import verify_parts

def write_ydr(name,sections,materials):
    if not(1<=len(sections)<=128 and len(sections)==len(materials)):
        raise ValueError("Invalid original section/material count")
    names=bytearray()
    def string(value):
        raw=value.encode("ascii")
        ptr=len(names)
        names.extend(raw+b"\0")
        return ptr
    drawable=string(re.sub("[^a-zA-Z0-9_.-]","_",name)[:80])
    refs=[]
    for i,(section,material) in enumerate(zip(sections,materials)):
        if not material or not material.isascii() or ".ymat@" not in material:
            raise ValueError("Invalid source-resolved YMAT slot")
        part=string(re.sub("[^a-zA-Z0-9_.-]","_",section["name"])[:80] or ("part"+str(i)))
        mat=string(material)
        refs.append((part,mat))
    begin=120
    gstart=begin+len(names)
    hdr=bytearray(120)
    struct.pack_into("<III",hdr,0,5,1,40)
    struct.pack_into("<QQQ",hdr,16,begin,len(names),gstart)
    struct.pack_into("<I",hdr,48,drawable)
    struct.pack_into("<I",hdr,56,len(sections))
    for i in range(3):
        struct.pack_into("<f",hdr,76+i*4,min(p["vertices"][j][i] for p in sections for j in range(len(p["vertices"]))))
        struct.pack_into("<f",hdr,88+i*4,max(p["vertices"][j][i] for p in sections for j in range(len(p["vertices"]))))
    geometry=bytearray(72)
    struct.pack_into("<II",geometry,0,len(sections),1)
    for (name_off,mat_off),section in zip(refs,sections):
        vertices=section["vertices"]
        indices=section["indices"]
        if not vertices or not indices or len(indices)%3:
            raise ValueError("Invalid original LOD0 triangles")
        if len(vertices)>200000 or len(indices)>600000:
            raise ValueError("Original submesh exceeds current ABI limits")
        descriptor=bytearray(52)
        struct.pack_into("<IIII",descriptor,0,name_off,mat_off,len(vertices),len(indices))
        struct.pack_into("<II",descriptor,40,1,48)
        geometry.extend(descriptor)
        # Native YDR vertex stride=80: 32 bytes POSITION/NORMAL/UV
        # followed immediately by 48 bytes reserved per vertex.
        # NEVER append the full 32-byte stream and then all padding;
        # that makes every vertex after the first appear corrupted to GPU.
        for vertex in vertices:
            geometry.extend(struct.pack("<8f",*vertex))
            geometry.extend(bytes(48))
        geometry.extend(struct.pack("<"+str(len(indices))+"I",*indices))
    struct.pack_into("<QQ",hdr,104,gstart,len(geometry))
    return pack_nef8(bytes(hdr)+bytes(names)+bytes(geometry),2,1)

def split_sections(vertices,indices,parts):
    sections=[]
    at_vertex=at_index=0
    for order,part in enumerate(parts):
        count=int(part["vertices"])
        triangles=int(part["triangles"])
        chunk=vertices[at_vertex:at_vertex+count]
        faces=[v-at_vertex for v in indices[at_index:at_index+3*triangles]]
        if any(index<0 or index>=count for index in faces):
            raise ValueError("Original section index partition mismatch")
        sections.append({"name":part["node"]+"_"+str(order),
                         "source_material":part["source_material"],
                         "vertices":chunk,"indices":faces})
        at_vertex+=count;at_index+=3*triangles
    if at_vertex!=len(vertices) or at_index!=len(indices):
        raise ValueError("Original LOD0 section lengths mismatch")
    return sections

def get_variants():
    refs=defaultdict(Counter)
    for name in ("ActionRPG_P","ActionRPG_Dungeon02_Asset","ActionRPG_Dungeon02_Lights"):
        doc=json.loads((MIGRATION/"exported_worlds"/(name+".json")).read_text("utf-8"))
        for actor in doc["actors"]:
            found={}
            for c in actor["components"]:
                key=c.get("name","")
                if key not in found or c.get("type")=="InstancedStaticMeshComponent":
                    found[key]=c
            for comp in found.values():
                mesh=comp.get("asset","").split(".",1)[0]
                if mesh.startswith("/Game/"):
                    refs[mesh][tuple(x.split(".",1)[0] for x in comp.get("materials",[]))]+=1
    return refs

def cook():
    source_models=json.loads(GEOMETRY_LIBRARY.read_text("utf-8"))["models"]
    source_materials=json.loads(MATERIAL_LIBRARY.read_text("utf-8"))["materials"]
    by_package={row["unreal_material"]:row["native_reference"]
                for row in source_materials}
    by_name=defaultdict(list)
    for source,native in by_package.items():
        by_name[source.rpartition("/")[2].casefold()].append(native)
    all_variants=get_variants()
    manifest={"schema":"northstar.actionrpg.rebound_materials.v1",
              "notes":["Original LOD0 geometry; per-section material refs preserved",
                       "Unreal shader graphs approximated by source-param PBR YMAT",
                       "Instance material variants authored as separate render assets",
                       "Old authored YDR backed up before replacement"],
              "models":{}}
    total_scenes=0
    updates=0
    for relative,meta in sorted(source_models.items()):
        original=MODEL_ROOT/Path(relative).with_suffix(".ydr")
        if not original.is_file():
            manifest["models"][relative]={"status":"skipped_missing_original"}
            continue
        glb=MIGRATION/meta["glb"]
        vertices,indices,parts,materials,_,_=glb_geometry(glb)
        sections=split_sections(vertices,indices,parts)
        mesh_package="/Game/"+str(Path(relative).with_suffix("")).replace("\\","/")
        choices=all_variants.get(mesh_package,Counter())
        selected=[]
        for section in sections:
            name=section["source_material"].casefold()
            matches=by_name.get(name,[])
            selected.append(matches[0] if len(matches)==1 else
                            "materials/unreal/import_unresolved.ymat@unresolved")
        original_slots=[s["source_material"] for s in sections]
        variants={}
        variants[tuple(original_slots)]=None  # traceable native source-slot identity
        for override,frequency in choices.most_common():
            slot_refs=[]
            for i,section in enumerate(sections):
                if i<len(override) and override[i] in by_package:
                    slot_refs.append(by_package[override[i]])
                else:
                    slot_refs.append(selected[i])
            if tuple(slot_refs)==tuple(selected):continue
            key=hashlib.sha256("|".join(override).encode("utf-8")).hexdigest()[:10]
            variant_path=original.with_name(original.stem+"__mat_"+key+".ydr")
            body=write_ydr(variant_path.stem,sections,slot_refs)
            if variant_path.exists():
                if variant_path.read_bytes()!=body:
                    raise FileExistsError("Variant asset changed: "+str(variant_path))
            else:
                variant_path.write_bytes(body)
                updates+=1
            verify_parts(variant_path,slot_refs)
            variants[override]=variant_path.relative_to(PROJECT/"assets").as_posix()
        body=write_ydr(original.stem,sections,selected)
        existing=original.read_bytes()
        if body!=existing:
            expected=meta["native_sha256"]
            if hashlib.sha256(existing).hexdigest()!=expected:
                raise ValueError("Native model was independently edited: "+relative)
            backup=MIGRATION/"backups_before_material_rebind"/Path(relative).with_suffix(".ydr")
            backup.parent.mkdir(parents=True,exist_ok=True)
            if backup.exists() and backup.read_bytes()!=existing:
                raise FileExistsError("Backup conflict "+str(backup))
            if not backup.exists():shutil.copy2(original,backup)
            original.write_bytes(body)
            updates+=1
        verify_parts(original,selected)
        manifest["models"][mesh_package]={
            "status":"native_materials_rebound",
            "native_mesh":original.relative_to(PROJECT/"assets").as_posix(),
            "lod0_parts":len(sections),
            "source_fbx_materials":original_slots,
            "source_ymat_bindings":selected,
            "unresolved_parts":sum(ref.endswith("ymat@unresolved") for ref in selected),
            "source_variations":[
                {"source_materials":list(override),
                 "instances":count,
                 "variant_native_mesh":variants.get(override) or
                     original.relative_to(PROJECT/"assets").as_posix()}
                for override,count in choices.most_common()
            ],
            "source_sha256":meta["source_fbx_sha256"],
            "native_sha256":hashlib.sha256(original.read_bytes()).hexdigest(),
        }
    output=REPORT
    output.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    rows=list(manifest["models"].values())
    return {
        "processed":len(rows),
        "rebound":sum(x.get("status")=="native_materials_rebound" for x in rows),
        "original_material_parts":sum(x.get("lod0_parts",0) for x in rows),
        "unresolved_material_parts":sum(x.get("unresolved_parts",0) for x in rows),
        "material_variants":sum(
            sum(v["variant_native_mesh"]!=x["native_mesh"]
                for v in x.get("source_variations",[]))
            for x in rows if x.get("status")=="native_materials_rebound"),
        "updated_binary_assets":updates,
        "report":str(REPORT)
    }

if __name__=="__main__":
    print(json.dumps(cook(),ensure_ascii=False,indent=2))
