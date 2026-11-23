#!/usr/bin/env python3
"""Install reusable GTA traffic-signal prefab definitions into engine sharedAssets.

Reusable text .nprefab definitions are source-controlled. The licensed GTA YFT
geometry and YTD textures are installed ONLY from the owner's local copy and
ignored by git. No copyrighted binary asset is shipped with the engine.
"""
from __future__ import annotations
import hashlib
import json
from pathlib import Path
import shutil
import sys

ROOT=Path(__file__).resolve().parents[2]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
ASSETS=ROOT.parent/"Projects/VehicleSystemsTest/assets"
MODEL_DIR=SHARED/"models/vehicle_lab"
PREFABS=SHARED/"prefabs/traffic"
CONFIG="auto 12 3 15 0"
MODEL_PARTS={
    "01a":[
        "prop_traffic_01a_00_spec",
        "prop_traffic_01a_01_default_spec",
        "prop_traffic_01a_02_emissivenight_geomnightonly",
        "prop_traffic_01a_03_spec"],
    "02a":["prop_traffic_02a_00_default"]
}

def entity(entity_id:int,parent_id:int,name:str,asset:str,visible:bool)->str:
    import json
    # V3 grammar: entity id parent "name" "layer" "cell" "room"
    # "asset" xyz size RRGGBB oldPlayer mass rotation scale lod visible collision
    return (
        f'entity {entity_id} {parent_id} {json.dumps(name)} "Default" "" "" '
        f'{json.dumps(asset)} 0 0 0 1.0 FFFFFF 0 0 '
        f'0 0 0 1 1 1 0 1000000 {int(visible)} 0'
    )

def component(entity_id:int,type_name:str,payload:str)->str:
    return f'component {entity_id} "{type_name}" 1 "{payload.encode("utf-8").hex()}"'

def prefab(name:str,parts:list[str])->str:
    code=name.upper()
    lines=[
        "NorthStarCpp.Scene 3",
        f'scene "Traffic Light {code}"',
        "streaming 150 220 1",
        "stream_budget 64 64",
        'layer "Default" 1',
        "# Install as one parented prefab; the root remains visible in Outliner.",
        "# Auto junction signal ID becomes this instance's remapped stable root ID.",
        entity(1,0,f"Traffic Light {code}","",False),
        component(1,"northstar.vehicle.signal_controller",CONFIG),
    ]
    next_id=2
    for mesh in parts:
        lines.append(entity(next_id,1,mesh,
            "models/vehicle_lab/"+mesh+".ydr",True))
        next_id+=1
    for color in ("red","yellow","green"):
        mesh=f"prop_traffic_{name}_emissive_{color}"
        lines.append(entity(next_id,1,"Traffic Lens "+color.upper(),
            "models/vehicle_lab/"+mesh+".ydr",False))
        lines.append(component(next_id,"northstar.vehicle.signal_lens",color))
        next_id+=1
    return "\n".join(lines)+"\n"

def copy_private(source:Path,target:Path)->bool:
    if not source.is_file():
        raise FileNotFoundError("Run tools/dev/import_traffic_signals.py first: "+str(source))
    target.parent.mkdir(parents=True,exist_ok=True)
    data=source.read_bytes()
    if target.is_file() and hashlib.sha256(data).digest()==hashlib.sha256(target.read_bytes()).digest():
        return False
    target.write_bytes(data)
    return True

def install():
    PREFABS.mkdir(parents=True,exist_ok=True)
    count=0
    for kind,parts in MODEL_PARTS.items():
        file=PREFABS/f"traffic_light_{kind}.nprefab"
        expected=prefab(kind,parts)
        if not file.is_file() or file.read_text(encoding="utf8")!=expected:
            file.write_text(expected,encoding="utf8")
        for mesh in parts+[f"prop_traffic_{kind}_emissive_{c}"
                           for c in ("red","yellow","green")]:
            count+=copy_private(ASSETS/"models/vehicle_lab"/(mesh+".ydr"),
                                MODEL_DIR/(mesh+".ydr"))
    count+=copy_private(ASSETS/"materials/original_traffic.ymat",
                       SHARED/"materials/original_traffic.ymat")
    count+=copy_private(ASSETS/"materials/original_traffic.ymat.xml",
                       SHARED/"materials/original_traffic.ymat.xml")
    count+=copy_private(ASSETS/"textures/vehicle_lab/original_traffic.ytd",
                       SHARED/"textures/vehicle_lab/original_traffic.ytd")
    # .gitignore files intentionally live beside the protected local binaries.
    ignored={
        MODEL_DIR/".gitignore":"prop_traffic_*.ydr\n",
        SHARED/"textures/vehicle_lab/.gitignore":"original_traffic.ytd\n",
        SHARED/"materials/.gitignore":"original_traffic.ymat\noriginal_traffic.ymat.xml\n",
    }
    for p,lines in ignored.items():
        p.parent.mkdir(parents=True,exist_ok=True)
        old=p.read_text(encoding="utf8") if p.exists() else ""
        missing="".join(line for line in lines.splitlines(keepends=True)
                        if line.strip() not in old.splitlines())
        if missing:p.write_text(old+("\n" if old and not old.endswith("\n") else "")+missing,
                                encoding="utf8")
    print(json.dumps({"prefabs":[str(PREFABS/f"traffic_light_{x}.nprefab")
                                for x in MODEL_PARTS],
                      "private_assets_copied":count,
                      "private_source_files_git_ignored":True,
                      "source_root":str(ASSETS)},indent=2))

if __name__=="__main__":install()
