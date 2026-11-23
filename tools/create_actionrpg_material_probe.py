#!/usr/bin/env python3
"""Build a native material-render diagnostic from original ActionRPG texture data.

The *geometry* is a simple NorthStar test cube, NOT recovered Unreal mesh data.
The YTD diffuse/normal textures and resulting YMAT are source-derived.
"""
from __future__ import annotations
import json
from pathlib import Path
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
MATERIAL="materials/unreal/Environment/Textures/Rock/M_Cave_Rock_01.ymat@M_Cave_Rock_01"
ASSET="models/unreal/actionrpg_rock_material_probe.ydr"
SCENE=PROJECT/"material_probe.nscn"
from tools.create_abby_pistol_demo import entity
from tools.dev.scene_binary import _text,pack_listfile,validate_nef8_scene
from tools.dev.create_vehicle_lab_art import strict_native_ydr,cuboid
from tools.dev.convert_rustsea_native import verify as verify_ydr
from tools.create_terrain_explorer_demo import source_player_records


def create():
    ymat=PROJECT/"assets"/MATERIAL.split("@")[0]
    if not ymat.is_file():
        raise FileNotFoundError("Required original-texture YMAT: "+str(ymat))
    vertices,indices=cuboid(-2.2,-0.25,-2.2,2.2,2.7,2.2)
    vertices=[(x,y,z,nx,ny,nz,u*2,v*2)
              for x,y,z,nx,ny,nz,u,v in vertices]
    output=PROJECT/"assets"/ASSET
    output.parent.mkdir(parents=True,exist_ok=True)
    payload=strict_native_ydr("actionrpg_rock_material_probe",MATERIAL,vertices,indices)
    if output.exists() and output.read_bytes()!=payload:
        raise FileExistsError("Refusing to overwrite existing native mesh")
    output.write_bytes(payload)
    verify_ydr(output,MATERIAL)

    from_base,ids=source_player_records()
    records=[(1,0,_text("ActionRPG Original Material Render Probe")+
              struct.pack("<fffII",220.0,320.0,1.0,80,80))]
    records.extend(from_base)
    uid=max(ids)+1
    records.append(entity("Original Cave Rock Texture / Native Test Geometry",
                          uid,0,0,5,1.0,0xAAAAAA,0.0,
                          asset=ASSET,visible=True,collision=False))
    records.append(entity("Ground Collider",uid+1,0,-24,0,24,0x445151,0.0,
                          visible=False,collision=True))
    encoded=pack_listfile(records,record_versions={2:2})
    validate_nef8_scene(encoded)
    SCENE.parent.mkdir(parents=True,exist_ok=True)
    if SCENE.exists() and SCENE.read_bytes()!=encoded:
        raise FileExistsError("Refusing to overwrite an authored scene preview")
    SCENE.write_bytes(encoded)
    report={
        "schema":"northstar.actionrpg.material_probe.v1",
        "scene":str(SCENE),
        "mesh":ASSET,
        "source_derived_material":MATERIAL,
        "mesh_geometry":"NorthStar test geometry only; not from Unreal asset",
        "records":len(records),
        "fidelity":"source diffuse/normal + heuristic native PBR values"
    }
    (SCENE.with_suffix(".report.json")).write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return report


if __name__=="__main__":
    print(json.dumps(create(),ensure_ascii=False,indent=2))
