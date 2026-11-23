#!/usr/bin/env python3
"""Author a local, actual Cyberpunk 2077 street subset from decoded RED4 sectors.

Reads native WolvenKit streamingsector JSON, preserves instance positions,
rotations and scales, and retains exact references to original meshes.
Only separately exported game meshes are admitted into .nscn. Never invent
or silently replace geometry. Missing REDengine material shaders remain
reported as a fidelity limitation. Assets stay private and gitignored.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.create_abby_pistol_demo import entity
from tools.dev.scene_binary import _text, pack_listfile, read_nef8_scene_records, validate_nef8_scene
from tools.pack_native_ymat import build_ymat
from tools.dev.cp77_glb_to_ydr import to_native

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SOURCE=PROJECT/"nightcity_street_original"
SRC_FIXTURE=ROOT.parent/"Projects/TerrainExplorerDemo/main.nscn"
OUTPUT=PROJECT/"assets/models/cp77_street"
ORIGIN=(-1120.0,1700.0,18.0)
MAX_RANGE=75.0
ALLOWED_TYPES={
    "worldCookedStaticMeshNode","worldMeshNode","worldDecorationMeshNode",
    "worldRotatingMeshNode","worldDynamicMeshNode",
}
# No collision/occlusion proxy meshes, physics debris or zero-transform instancing
# incorrectly represented as ordinary standalone static meshes.

def label(data):
    n=struct.unpack_from("<H",data)[0]
    return data[2:2+n].decode("utf-8")

def player_components():
    items=read_nef8_scene_records(SRC_FIXTURE.read_bytes())
    wanted={"Demo Pawn","PlayerController","CharacterMotor","Camera",
            "SkeletalMesh","DirectionalLight","SkyLight"}
    ids={uid for kind,uid,blob in items if kind==2 and label(blob) in wanted}
    seen={label(blob) for kind,uid,blob in items if kind==2 and uid in ids}
    if seen!=wanted:
        raise RuntimeError("NorthStar playable fixture mismatch: "+repr(wanted-seen))
    return [(kind,uid,blob) for kind,uid,blob in items if kind in (2,7) and uid in ids],max(ids)

def reference(obj):
    if not isinstance(obj,dict):return ""
    ref=obj.get("mesh",{})
    if not isinstance(ref,dict):return ""
    raw=ref.get("DepotPath",{})
    return str(raw.get("$value","")) if isinstance(raw,dict) else ""

def instances():
    results=[]
    for path in sorted(SOURCE.rglob("*.streamingsector.json")):
        content=json.loads(path.read_text(encoding="utf-8"))
        chunk=content["Data"]["RootChunk"]
        definitions={}
        for idx,node in enumerate(chunk["nodes"]):
            obj=node.get("Data") or {}
            typ=obj.get("$type","")
            if typ not in ALLOWED_TYPES:continue
            buf=obj.get("buffer")
            inner=(buf.get("Data") or {}).get("InnerNodes",[]) if isinstance(buf,dict) and isinstance(buf.get("Data"),dict) else []
            if inner:
                for slot,item in enumerate(inner):
                    mesh=reference(item)
                    if mesh.lower().endswith(".mesh"):
                        definitions[(idx,slot)]=(mesh,typ)
            else:
                mesh=reference(obj)
                if mesh.lower().endswith(".mesh"):
                    definitions[(idx,4294967295)]=(mesh,typ)
        for index,item in enumerate(chunk["nodeData"]["Data"]):
            key=(int(item["nodeIdx"]),int(item.get("instanceIndex",4294967295)))
            if key not in definitions:continue
            mesh,typ=definitions[key]
            position=item["transform"]["position"]
            x,y,z=(float(position[axis]) for axis in "XYZ")
            if not all(math.isfinite(q) for q in (x,y,z)):continue
            if abs(x-ORIGIN[0])>MAX_RANGE or abs(y-ORIGIN[1])>MAX_RANGE:
                continue
            if not -40<z<150:continue
            # Ignore far-distance occluder proxies; never confuse with physical road.
            quat=item["transform"].get("orientation",{})
            rotation=[float(quat.get(k, 1 if k=="r" else 0)) for k in ("i","j","k","r")]
            scale=item.get("scale") or {"X":1,"Y":1,"Z":1}
            scale=[float(scale.get(k,1)) for k in "XYZ"]
            results.append(dict(mesh=mesh.replace("/","\\"),node_type=typ,source_sector=path.name.removesuffix(".json"),
                                source_node_idx=key[0],source_instance_idx=key[1],instance_slot=index,
                                source_position=[x,y,z],source_orientation=rotation,source_scale=scale))
    return results

def select(rows):
    counter=Counter(r["mesh"] for r in rows)
    streets=sorted((x for x in counter if "\\street\\" in x and "street_a_" in x),
                   key=lambda p:(-counter[p],p))[:24]
    arch=sorted((x for x in counter if "\\architecture\\" in x),
                key=lambda p:(-counter[p],p))[:40]
    utilities=sorted((x for x in counter if
                      ("\\advertising\\" in x or "\\public_utility\\" in x or
                       "\\electronics\\" in x or "\\small_shops\\" in x)),
                     key=lambda p:(-counter[p],p))[:18]
    chosen=list(dict.fromkeys(streets+arch+utilities))
    return chosen,counter

def material_group(name):
    path=name.lower()
    if "\\street\\" in path or "sidewalk" in path:return "concrete"
    if "advertising" in path or "billboard" in path or "neon" in path:return "signage"
    if "metal" in path or "vent" in path or "utility" in path:return "metal"
    if "architecture" in path:return "architecture"
    return "props"

def materials():
    parent=PROJECT/"assets/materials"
    parent.mkdir(parents=True,exist_ok=True)
    root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
    palette={
        "concrete":("0.44,0.46,0.49,1",".91","0"),
        "architecture":("0.34,0.38,0.43,1",".76",".08"),
        "metal":("0.46,0.47,0.51,1",".48",".75"),
        "signage":("0.27,0.7,0.83,1",".38",".08"),
        "props":("0.46,0.43,0.40,1",".82",".05")
    }
    for name,(color,rough,metal) in palette.items():
        mat=ET.SubElement(root,"Material",name=name,shader="pbr.default")
        ET.SubElement(mat,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        ET.SubElement(mat,"Textures")
        params=ET.SubElement(mat,"Params")
        for key,kind,value in (("base_color","color",color),("roughness","float",rough),("metallic","float",metal)):
            ET.SubElement(params,"Param",name=key,type=kind,value=value)
    ET.indent(root,space="  ")
    raw=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")
    (parent/"cp77_street.ymat.xml").write_bytes(raw)
    (parent/"cp77_street.ymat").write_bytes(build_ymat(raw))
    return list(palette)

def quat_multiply(a,b):
    x,y,z,w=a;X,Y,Z,W=b
    return (w*X+x*W+y*Z-z*Y,
            w*Y-x*Z+y*W+z*X,
            w*Z+x*Y-y*X+z*W,
            w*W-x*X-y*Y-z*Z)

def rotate_red4_to_northstar(q):
    # Rotation of the world basis around X by -90 degrees: RED Z-up -> Y-up.
    basis=(-math.sqrt(.5),0.0,0.0,math.sqrt(.5))
    inv=(-basis[0],-basis[1],-basis[2],basis[3])
    x,y,z,w=quat_multiply(quat_multiply(basis,q),inv)
    norm=math.sqrt(x*x+y*y+z*z+w*w)
    if norm<1e-6:return [0,0,0]
    x,y,z,w=(v/norm for v in (x,y,z,w))
    # Extrinsic XYZ / standard quaternion-to-Euler degrees. Original quaternion
    # is also retained in JSON for later engine-specific transform validation.
    roll=math.atan2(2*(w*x+y*z),1-2*(x*x+y*y))
    pitch=math.asin(max(-1.0,min(1.0,2*(w*y-z*x))))
    yaw=math.atan2(2*(w*z+x*y),1-2*(y*y+z*z))
    return [math.degrees(v) for v in (roll,pitch,yaw)]

def entity_at(name,uid,row,asset):
    pos=row["source_position"]
    x,y,z=(pos[0]-ORIGIN[0],pos[2]-ORIGIN[2],-(pos[1]-ORIGIN[1]))
    base=entity(name,uid,x,y,z,1.0,0x9B9B9B,0,
                asset=asset,visible=True,collision=False)
    raw=bytearray(base[2])
    # Payload trailer: 3x rotation f32, 3x scale f32, 2x f32 and 2 flags.
    rot=rotate_red4_to_northstar(row["source_orientation"])
    s=row["source_scale"]
    local_scale=(s[0],s[2],s[1])
    struct.pack_into("<6f",raw,len(raw)-34,*rot,*local_scale)
    return (2,uid,bytes(raw))

def source_digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()

def run():
    if not SOURCE.is_dir():raise RuntimeError("Missing extracted original sectors")
    rows=instances()
    chosen,counter=select(rows)
    if not chosen:raise RuntimeError("No directly referenced street geometry")
    material_groups=materials()
    # Match full basename; basename collisions are omitted to avoid wrong meshes.
    name_frequency=Counter(Path(x).name.lower() for x in chosen)
    unique=[x for x in chosen if name_frequency[Path(x).name.lower()]==1]
    imported={}
    failures={}
    for ref in unique:
        name=Path(ref).stem
        source=PROJECT/"cp77_export"/Path(ref).with_suffix(".glb")
        if not source.is_file():
            failures[ref]="GLB missing (export exact source .mesh with WolvenKit)"
            continue
        target=OUTPUT/(name+".ydr")
        try:
            details=to_native(source,target,"materials/cp77_street.ymat@"+material_group(ref))
            imported[ref]={**details,"asset_path":"models/cp77_street/"+target.name}
        except Exception as exc:
            failures[ref]=f"GLB to native YDR failed: {exc}"
    fixtures,last_id=player_components()
    records=[(1,0,_text("Night City — Original RED4 Street Subset")+
              struct.pack("<fffII",160,320,1,64,64)),*fixtures]
    placed=[]
    uid=last_id+1
    cap_by_mesh=Counter()
    for row in rows:
        info=imported.get(row["mesh"])
        if info is None:continue
        if cap_by_mesh[row["mesh"]]>=28:continue
        if len(placed)>=750:break
        name=Path(row["mesh"]).stem
        e=entity_at(f"CP77 {name[:45]} {uid}",uid,row,info["asset_path"])
        records.append(e)
        cap_by_mesh[row["mesh"]]+=1
        placed.append({**row,"entity_id":uid,"native_asset":info["asset_path"]})
        uid+=1
    if not placed:raise RuntimeError("No exported GLBs. Extract/export mesh dependencies first.")
    out=PROJECT/"original_street.nscn"
    cooked=pack_listfile(records,record_versions={2:2})
    if validate_nef8_scene(cooked)!=len(records):raise RuntimeError("Invalid NEF8 scene")
    out.write_bytes(cooked)
    manifest={
        "schema":"northstar.cp77.authentic-street.v1",
        "meaning":"Real source geometry and source transforms. NOT a complete Cyberpunk scene.",
        "source_game":r"C:\Games\Cyberpunk 2077",
        "source_sector_count":len(list(SOURCE.rglob("*.streamingsector.json"))),
        "source_node_instances":sum(len(json.loads(p.read_text())["Data"]["RootChunk"]["nodeData"]["Data"]) for p in SOURCE.rglob("*.streamingsector.json")),
        "authentic_mesh_paths_selected":len(chosen),
        "native_meshes_imported":len(imported),
        "authentic_mesh_placements_in_scene":len(placed),
        "scene_records":len(records),
        "origin_red4_xyz":ORIGIN,
        "axis_conversion":"(x,y,z) source -> (x,z,-y) NorthStar",
        "quaternion_conversion":"Rx(-90)*Q_RED*Rx(+90), extrinsic XYZ Euler degrees; GPU verification pending",
        "material_fidelity":"PLACEHOLDER PBR MATERIALS: original .mi/.xbm material dependencies not yet reconstructed",
        "original_collision_fidelity":"NOT IMPLEMENTED: sector collision nodes/physics resources missing",
        "original_light_fidelity":"NOT IMPLEMENTED: original REDengine light transforms/shaders not imported",
        "excluded_node_types":"RED4 entities, proxy/occlusion, instanced world transforms, decals, effects, collision and navigation",
        "source_assets":imported,
        "missing_asset_exports":failures,
        "placements":placed,
        "no_game_assets_in_git":True
    }
    (PROJECT/"original_street_manifest.json").write_text(
        json.dumps(manifest,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    (PROJECT/"run_original.cmd").write_text(
        '@echo off\r\nsetlocal\r\nfor %%I in ("%~dp0..\\..") do set "ROOT=%%~fI"\r\n'
        'if not defined NORTHSTARCPP_PLAYER_EXE set "NORTHSTARCPP_PLAYER_EXE=%ROOT%\\out\\build\\northstarcpp_player.exe"\r\n'
        'if not exist "%NORTHSTARCPP_PLAYER_EXE%" (echo ERROR: NorthStar Player missing & exit /b 2)\r\n'
        'if not defined NORTHSTARCPP_RENDER_PROVIDER set "NORTHSTARCPP_RENDER_PROVIDER=d3d12"\r\n'
        'cd /d "%ROOT%"\r\n'
        '"%NORTHSTARCPP_PLAYER_EXE%" --scene "%~dp0original_street.nscn" --shared-assets "%ROOT%\\engine\\northstarcpp\\resources\\sharedAssets" --explore %*\r\n'
        'exit /b %ERRORLEVEL%\r\n',encoding="utf-8")
    return {k:v for k,v in manifest.items() if k in (
        "source_sector_count","source_node_instances","authentic_mesh_paths_selected",
        "native_meshes_imported","authentic_mesh_placements_in_scene","scene_records",
        "material_fidelity","original_collision_fidelity")}

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--selection",action="store_true",help="Print original source mesh selection")
    p.add_argument("--verify",action="store_true",help="Validate an existing original_street.nscn")
    args=p.parse_args()
    if args.selection:
        selection,counts=select(instances())
        print(json.dumps({"paths":selection,"count":len(selection)},indent=2))
    elif args.verify:
        scene=PROJECT/"original_street.nscn"
        manifest=json.loads((PROJECT/"original_street_manifest.json").read_text())
        count=validate_nef8_scene(scene.read_bytes())
        assert count==manifest["scene_records"],(count,manifest["scene_records"])
        print(json.dumps({"status":"valid","records":count,"placed":manifest["authentic_mesh_placements_in_scene"]}))
    else:print(json.dumps(run(),indent=2))
