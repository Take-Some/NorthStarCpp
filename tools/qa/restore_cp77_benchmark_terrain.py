#!/usr/bin/env python3
"""Restore the original RED4 city terrain mesh cells beneath the camera track.

Original .mesh are read from the installed basegame_3_nightcity_terrain.archive,
never approximated with a flat plane. WolvenKit's GLB terrain export omits
normals and UV0: compute those vertex attributes without modifying positions
or index topology. RED4 physical-material splat blending is not yet reconstructed;
an original asphalt MLTemplate is used as an explicitly provisional undercoat.
Existing scene records are retained byte-for-byte after NEF8 repacking.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
QA=ROOT/"out/qa/cp77_terrain_recovery"
GAME=Path(r"C:\Games\Cyberpunk 2077")
ARCHIVE=GAME/"archive/pc/content/basegame_3_nightcity_terrain.archive"
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=ROOT/"out/tools/dotnet"
RAW=PROJECT/"cp77_terrain_raw"
EXPORTED=PROJECT/"cp77_terrain_export"
PROCESSED=PROJECT/"cp77_terrain_processed"
NATIVE=PROJECT/"assets/models/cp77_terrain"
MATERIAL="materials/cp77_official.ymat@cp77_terrain_asphalt_undercoat"
TERRAIN_PREFIX=r"base\worlds\03_night_city\sectors\_global\terrain"

def fnv1a64(ref:str)->int:
    state=14695981039346656037
    for b in ref.lower().encode("utf-8"):
        state=((state^b)*1099511628211)&0xffffffffffffffff
    return state

def selected_cells(margin=384.0):
    meta=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf-8"))
    ox,oy,_=meta["reference_origin_xyz"]
    shots=json.loads((PROJECT/"assets/cinematics/cp77_official_benchmark.camera-cutscene.json").read_text(
        encoding="utf-8"))["shots"]
    positions=[(ox+key["position"][0],oy-key["position"][2])
               for shot in shots for key in shot["track"]["keyframes"]]
    def bounds(axis):
        low=min(pt[axis] for pt in positions)-margin
        high=max(pt[axis] for pt in positions)+margin
        return (16384+math.ceil((low-64)/128),
                16384+math.floor((high+64)/128))
    ix=bounds(0);iy=bounds(1)
    chosen=[]
    for x in range(ix[0],ix[1]+1):
        for y in range(iy[0],iy[1]+1):
            chosen.append((x,y,TERRAIN_PREFIX+f"\\terrain_aaayaai_cell_{x}_{y}.mesh"))
    region={"camera_x":[min(v[0] for v in positions),max(v[0] for v in positions)],
            "camera_y":[min(v[1] for v in positions),max(v[1] for v in positions)],
            "margin_m":margin,"x_indices":ix,"y_indices":iy}
    # RED4 terrain intentionally omits some cells (cut-outs near city meshes).
    # Never synthesize them or treat nonexistent source hashes as an error.
    available_index=QA/"terrain_archive_filelist.txt"
    if available_index.is_file():
        available=set(available_index.read_text(encoding="utf8").splitlines())
        region["source_cells_absent"]=[[x,y] for x,y,ref in chosen if ref not in available]
        chosen=[(x,y,ref) for x,y,ref in chosen if ref in available]
    return chosen,region

def runner(args, timeout=100):
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    cp=subprocess.run([str(CLI),*args],cwd=ROOT,env=env,stdout=subprocess.PIPE,
                      stderr=subprocess.PIPE,encoding="utf-8",errors="replace",
                      text=True,timeout=timeout)
    return {"command":args[0],"returncode":cp.returncode,
            "stdout":cp.stdout[-300:],"stderr":cp.stderr[-350:]}

def extract(selection):
    RAW.mkdir(parents=True,exist_ok=True)
    EXPORTED.mkdir(parents=True,exist_ok=True)
    QA.mkdir(parents=True,exist_ok=True)
    hashes=QA/"benchmark_terrain_hashes.txt"
    hashes.write_text("\n".join(str(fnv1a64(ref)) for _,_,ref in selection)+"\n",encoding="ascii")
    result=[]
    missing=[ref for x,y,ref in selection if not (RAW/Path(ref)).is_file()]
    if missing:
        result.append(runner(["unbundle","-p",str(ARCHIVE),"-o",str(RAW),
                              "--hash",str(hashes),"-v","Quiet"]))
    missing=[ref for _,_,ref in selection if not (RAW/Path(ref).with_suffix(".mesh.json")).is_file()]
    if missing:
        result.append(runner(["convert","s",str(RAW),"-r",r"\.mesh$","-v","Quiet"]))
    for _,_,ref in selection:
        if not (RAW/Path(ref)).is_file():
            raise FileNotFoundError("Original terrain archive mesh missing: "+ref)
    missing=[ref for _,_,ref in selection if not (EXPORTED/Path(ref).with_suffix(".glb")).is_file()]
    # Keep short batches independent. Existing GLBs are never overwritten.
    for offset in range(0,len(missing),12):
        batch=missing[offset:offset+12]
        stage=QA/f"export_batch_{offset//12:02d}"
        stage.mkdir(parents=True,exist_ok=True)
        result.append(runner(["export",*(str(RAW/Path(ref)) for ref in batch),
                              "-o",str(stage),"-gp",str(GAME),"-v","Quiet"],timeout=140))
        for ref in batch:
            f=stage/(Path(ref).stem+".glb")
            if not f.is_file() or f.stat().st_size<40:
                raise RuntimeError("Failed original terrain GLB conversion: "+ref)
            dest=EXPORTED/Path(ref).with_suffix(".glb")
            dest.parent.mkdir(parents=True,exist_ok=True)
            shutil.copy2(f,dest)
    return result

def enrich_glb(source:Path,destination:Path,cell_x:int,cell_y:int):
    """Append vertex normals and continuous world-planar UV0; leave all triangles as extracted."""
    original=source.read_bytes()
    magic,version,total=struct.unpack_from("<4sII",original,0)
    if magic!=b"glTF" or version!=2 or total!=len(original):
        raise ValueError("Not a valid GLB v2: "+str(source))
    json_len,json_tag=struct.unpack_from("<I4s",original,12)
    if json_tag!=b"JSON":raise ValueError("Missing GLB JSON")
    doc=json.loads(original[20:20+json_len])
    position=20+json_len
    bin_len,bin_tag=struct.unpack_from("<I4s",original,position)
    if bin_tag!=b"BIN\x00":raise ValueError("Missing GLB buffer")
    binary=bytearray(original[position+8:position+8+bin_len])
    views=doc["bufferViews"]
    accessors=doc["accessors"]
    def decode(accessor_id):
        spec=accessors[accessor_id]
        view=views[spec["bufferView"]]
        kinds={5121:("B",1),5123:("H",2),5125:("I",4),5126:("f",4)}
        fmt,size=kinds[spec["componentType"]]
        count={"SCALAR":1,"VEC2":2,"VEC3":3,"VEC4":4}[spec["type"]]
        stride=view.get("byteStride",size*count)
        start=view.get("byteOffset",0)+spec.get("byteOffset",0)
        return [struct.unpack_from("<"+fmt*count,binary,start+i*stride)
                for i in range(spec["count"])]
    def attach(values,width,attribute):
        while len(binary)%4:binary.append(0)
        offset=len(binary)
        for row in values:
            binary.extend(struct.pack("<"+"f"*width,*row))
        view=len(views);views.append({"buffer":0,"byteOffset":offset,
                                     "byteLength":len(values)*width*4})
        accessor=len(accessors)
        accessors.append({"bufferView":view,"componentType":5126,
                          "count":len(values),"type":"VEC3" if width==3 else "VEC2"})
        return accessor
    total_vertices=0;total_triangles=0
    for mesh in doc["meshes"]:
        for primitive in mesh["primitives"]:
            if primitive.get("mode",4)!=4:raise ValueError("Unsupported terrain primitive")
            positions=decode(primitive["attributes"]["POSITION"])
            indices=[x[0] for x in decode(primitive["indices"])]
            if len(indices)%3:raise ValueError("Nontriangle terrain indices")
            sums=[[0.0,0.0,0.0] for _ in positions]
            sign=0.0
            for i in range(0,len(indices),3):
                a,b,c=indices[i:i+3]
                p,q,t=positions[a],positions[b],positions[c]
                u=(q[0]-p[0],q[1]-p[1],q[2]-p[2])
                v=(t[0]-p[0],t[1]-p[1],t[2]-p[2])
                cross=(u[1]*v[2]-u[2]*v[1],
                       u[2]*v[0]-u[0]*v[2],
                       u[0]*v[1]-u[1]*v[0])
                sign+=cross[1]
                for k in (a,b,c):
                    for comp in range(3):sums[k][comp]+=cross[comp]
            facing=1 if sign>=0 else -1
            normals=[]
            for vector in sums:
                length=math.sqrt(sum(v*v for v in vector))
                normals.append(tuple(facing*v/length for v in vector)
                               if length>1e-9 else (0.0,1.0,0.0))
            xcenter=(cell_x-16384)*128
            ycenter=(cell_y-16384)*128
            # RED4 x/y world -> glTF x/-z. Continuous at cell boundaries;
            # native asphalt texture repeats across cells (3 metre material).
            uvs=[((xcenter+p[0])/3.0,(-ycenter+p[2])/3.0)
                 for p in positions]
            primitive["attributes"]["NORMAL"]=attach(normals,3,"NORMAL")
            primitive["attributes"]["TEXCOORD_0"]=attach(uvs,2,"TEXCOORD_0")
            total_vertices+=len(positions)
            total_triangles+=len(indices)//3
    doc["buffers"][0]["byteLength"]=len(binary)
    json_bytes=json.dumps(doc,separators=(",",":"),ensure_ascii=False).encode("utf8")
    json_bytes+=b" " * ((-len(json_bytes))%4)
    binary.extend(b"\x00"*((-len(binary))%4))
    result=bytearray(struct.pack("<4sII",b"glTF",2,12+8+len(json_bytes)+8+len(binary)))
    result.extend(struct.pack("<I4s",len(json_bytes),b"JSON"))
    result.extend(json_bytes)
    result.extend(struct.pack("<I4s",len(binary),b"BIN\x00"))
    result.extend(binary)
    destination.parent.mkdir(parents=True,exist_ok=True)
    destination.write_bytes(result)
    return {"vertices":total_vertices,"triangles":total_triangles}

def restore(selection):
    sys.path.insert(0,str(ROOT))
    from tools.dev.scene_binary import read_nef8_scene_records,pack_listfile,validate_nef8_scene
    from tools.dev.cp77_glb_parts_to_ydr import write_parts
    from tools.dev.verify_cp77_benchmark_materials import verify_materials
    from tools.pack_native_ymat import build_ymat
    import tools.create_cp77_official_benchmark as official
    official.configure()
    meta_file=PROJECT/"official_benchmark_manifest.json"
    meta_data=meta_file.read_bytes();manifest=json.loads(meta_data)
    scene_data=official.BENCH_SCENE.read_bytes()
    records=read_nef8_scene_records(scene_data)
    if len(records)!=manifest["native_scene_records"]:
        raise ValueError("Scene and metadata disagree before terrain import")
    by_name={tuple(x["source_terrain_cell"]) for x in manifest["placements"]
             if "source_terrain_cell" in x}
    chosen=[(x,y,ref) for x,y,ref in selection if (x,y) not in by_name]
    library=PROJECT/"assets/materials/cp77_official.ymat.xml"
    original_xml=library.read_bytes()
    root=ET.fromstring(original_xml)
    original_sources=json.loads(
        (PROJECT/"cp77_additional_material_manifest.json").read_text(
            encoding="utf8"))["source_texture_map"]
    mats={
      "base_color":r"base\surfaces\materials\asphalt\asphalt_generic\asphalt_generic_01_300_d.xbm",
      "normal":r"base\surfaces\materials\asphalt\asphalt_generic\asphalt_generic_01_300_n.xbm",
      "roughness":r"base\surfaces\materials\asphalt\asphalt_generic\asphalt_generic_01_300_r.xbm",
    }
    material_name=MATERIAL.split("@",1)[1]
    materials=[x for x in root.findall("Material") if x.get("name")==material_name]
    if not materials:
        entry=ET.SubElement(root,"Material",name=material_name,shader="pbr.default")
        ET.SubElement(entry,"Surface",blend="opaque",two_sided="true",alpha_cutoff="0")
        textures=ET.SubElement(entry,"Textures")
        for slot,ref in mats.items():
            native=original_sources[ref]["native_ref"]
            ET.SubElement(textures,"Texture",slot=slot,ref=native)
        params=ET.SubElement(entry,"Params")
        ET.SubElement(params,"Param",name="base_color",type="color",value="1,1,1,1")
        ET.SubElement(params,"Param",name="roughness",type="float",value="0.83")
        ET.SubElement(params,"Param",name="metallic",type="float",value="0")
    elif len(materials)>1:raise ValueError("Duplicate terrain undercoat material")
    ET.indent(root,space="  ")
    xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")+b"\n"
    native_xml=build_ymat(xml)
    if not chosen:
        return {"status":"already_imported","terrain_cells":len(by_name)}
    QA.mkdir(parents=True,exist_ok=True)
    stage=QA/"stage"
    stage.mkdir(parents=True,exist_ok=True)
    uid=max(record[1] for record in records)
    new=[]
    assets={}
    already_identical_assets=set()
    geometry_count={"vertices":0,"triangles":0}
    for x,y,ref in chosen:
        src=EXPORTED/Path(ref).with_suffix(".glb")
        prepared=PROCESSED/Path(ref).with_suffix(".glb")
        stats=enrich_glb(src,prepared,x,y)
        for key in geometry_count:geometry_count[key]+=stats[key]
        name=Path(ref).stem+".ydr"
        asset="models/cp77_terrain/"+name
        target=NATIVE/name
        pending=stage/name
        desc=write_parts(prepared,pending,lambda i,n,m:MATERIAL)
        if target.exists():
            # A previous benchmark rebuild can remove the terrain records
            # while leaving immutable generated original-source YDR assets.
            # Reuse ONLY if exact deterministic cooked bytes match.
            if hashlib.sha256(target.read_bytes()).digest()!=hashlib.sha256(pending.read_bytes()).digest():
                raise RuntimeError("Existing unregistered terrain YDR mismatches source: "+str(target))
            already_identical_assets.add(ref)
        desc.update({
            "asset_path":asset,
            "source_material_slots":["Terrain_material"]*desc["parts"],
            "terrain_depot_mesh":ref,
            "terrain_uv_projection":"original vertex topology, native world-planar UV",
            "terrain_source_material":"RED4 terrain CTerrainSetup; asphalt undercoat (not full terrain splatmap)",
        })
        assets[ref]=(pending,target,desc)
        uid+=1
        center_x=(x-16384)*128
        center_y=(y-16384)*128
        row={"mesh":ref,"node_type":"red4TerrainCell",
             "source_sector":"base/worlds/03_night_city/sectors/_global/terrain",
             "source_node_idx":0,"source_instance_idx":0,"instance_slot":0,
             "source_position":[center_x,center_y,0.0],
             "source_orientation":[0.0,0.0,0.0,1.0],
             "source_scale":[1.0,1.0,1.0],
             "source_terrain_cell":[x,y],
             "terrain_vertices_world_height":True,
             "entity_id":uid,"native_asset":asset}
        new.append(official.source.entity_at(f"CP77 terrain cell {x} {y}",uid,row,asset))
        manifest["placements"].append(row)
    manifest["assets"].update({ref:desc for ref,(_,_,desc) in assets.items()})
    manifest["native_compatible_assets"]=len(manifest["assets"])
    manifest["native_mesh_instances"]=len(manifest["placements"])
    manifest["native_terrain_mesh_instances"]=len(selection)
    manifest["native_scene_records"]=len(records)+len(new)
    manifest["source_mesh_sections"]=sum(item["parts"] for item in manifest["assets"].values())
    manifest["terrain_source_archive"]="basegame_3_nightcity_terrain.archive"
    manifest["terrain_shader_parity"]="provisional asphalt undercoat; RED4 terrain splat weights not reconstructed"
    manifest["terrain_camera_margin_m"]=384
    packed=pack_listfile([*records,*new],record_versions={2:2})
    if validate_nef8_scene(packed)!=len(records)+len(new):
        raise ValueError("NEF8 terrain validation failed")
    if read_nef8_scene_records(packed)[:len(records)]!=records:
        raise ValueError("Existing authored entities changed unexpectedly")
    backups=QA/"backup"
    backups.mkdir(parents=True,exist_ok=True)
    old_scene=backups/("scene_"+hashlib.sha256(scene_data).hexdigest()[:12]+".nscn")
    old_manifest=backups/("manifest_"+hashlib.sha256(meta_data).hexdigest()[:12]+".json")
    if not old_scene.exists():old_scene.write_bytes(scene_data)
    if not old_manifest.exists():old_manifest.write_bytes(meta_data)
    old_ymat=backups/("materials_"+hashlib.sha256(original_xml).hexdigest()[:12]+".ymat.xml")
    if not old_ymat.exists():old_ymat.write_bytes(original_xml)
    old_native=library.with_suffix("").read_bytes()
    original_native=backups/("materials_"+hashlib.sha256(old_native).hexdigest()[:12]+".ymat")
    if not original_native.exists():original_native.write_bytes(old_native)
    report={}
    published=[]
    try:
        NATIVE.mkdir(parents=True,exist_ok=True)
        for ref,(pending,target,_) in assets.items():
            if ref in already_identical_assets:
                pending.unlink(missing_ok=True)
            else:
                os.replace(pending,target);published.append(target)
        library.write_bytes(xml)
        library.with_suffix("").write_bytes(native_xml)
        meta_file.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
        official.BENCH_SCENE.write_bytes(packed)
        verify=verify_materials(PROJECT,manifest)
        if not verify["references_valid"]:
            raise ValueError("Native material/texture verification failed")
        report={
            "status":"applied","added_terrain_cells":len(new),
            "total_scene_mesh_instances":manifest["native_mesh_instances"],
            "terrain_source_vertices":geometry_count["vertices"],
            "terrain_source_triangles":geometry_count["triangles"],
            "original_scene_preserved":True,
            "terrain_reference":MATERIAL,
            "reused_source_verified_native_assets":len(already_identical_assets),
            "verification":verify,
            "source_archive":str(ARCHIVE),
            "terrain_shader_parity":"original mesh+placement+asphalt undercoat; full RED4 weightmaps pending",
        }
    except Exception:
        official.BENCH_SCENE.write_bytes(scene_data)
        meta_file.write_bytes(meta_data)
        library.write_bytes(original_xml)
        library.with_suffix("").write_bytes(old_native)
        for f in published:f.unlink(missing_ok=True)
        raise
    (QA/"terrain_restore_report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return report

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--extract",action="store_true")
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--verify",action="store_true")
    ap.add_argument("--margin",type=float,default=384)
    args=ap.parse_args()
    chosen,region=selected_cells(args.margin)
    output={"status":"plan","terrain_cells":len(chosen),"region":region}
    if args.extract:
        output["extract"]=extract(chosen)
    if args.apply:
        output["restore"]=restore(chosen)
    if args.verify:
        manifest=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
        registered={tuple(p["source_terrain_cell"]) for p in manifest["placements"]
                    if "source_terrain_cell" in p}
        output["verified_cells"]=sum((x,y) in registered for x,y,_ in chosen)
        output["missing_cells"]=[(x,y) for x,y,_ in chosen if (x,y) not in registered]
    print(json.dumps(output,indent=2,ensure_ascii=False))

if __name__=="__main__":
    main()
