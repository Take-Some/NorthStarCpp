#!/usr/bin/env python3
"""Build a standalone NorthStar CharacterSwitchLab scene (NEF8 Scene V3).

Preserve the verified Pawn, PlayerController, CharacterMotor, Camera and physics
of the reference training scene. Remove its authored skeletal visual: the
character-switch test deliberately owns the visual dynamically from JS.
"""
from __future__ import annotations
from pathlib import Path
import struct
from tools.dev.scene_binary_v2 import read_records, pack_listfile

ROOT=Path(__file__).resolve().parents[2]
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo/main.nscn"
OUTPUT=ROOT.parent/"Projects/CharacterSwitchLab/main.nscn"
# Original scene uses one player Pawn, rigid floor, collision rails, lights.
# The authored SkeletalMesh is deliberately absent.
KEEP={1,2,27,28,29,30,31,32,33,34,35,36,37,38,39,41,42,43,45,46}
REMOVE={44}
NAME="Character Switch Lab"

def build():
    records=read_records(SOURCE.read_bytes())
    names={}
    for kind,id_,body in records:
        if kind==2:
            n=struct.unpack_from("<H",body)[0]
            names[id_]=body[2:2+n].decode("utf8")
    assert set(names).issuperset(KEEP|REMOVE)
    assert names[44]=="SkeletalMesh"
    assert names[1]=="Demo Pawn" and names[41]=="PlayerController"
    assert names[42]=="CharacterMotor" and names[43]=="Camera"
    filtered=[]
    for kind,id_,body in records:
        if (kind==2 or kind>=7) and id_ not in KEEP:
            continue
        if kind==1:
            n=struct.unpack_from("<H",body)[0]
            title=NAME.encode("utf8")
            body=struct.pack("<H",len(title))+title+body[2+n:]
        filtered.append((kind,id_,body))
    assert len(filtered)>=20 and all(not (kind==2 and id_==44) for kind,id_,_ in filtered)
    candidate=pack_listfile(filtered,record_versions={2:2})
    roundtrip=read_records(candidate)
    assert roundtrip==filtered
    assert not any(kind>=7 and id_==44 for kind,id_,_ in roundtrip)
    if OUTPUT.exists():
        if OUTPUT.read_bytes()!=candidate:
            old=read_records(OUTPUT.read_bytes())
            if old!=filtered:
                raise FileExistsError("Refusing to replace edited CharacterSwitchLab scene")
            OUTPUT.write_bytes(candidate)
            state="UPDATED"
        state="UNCHANGED"
    else:
        OUTPUT.parent.mkdir(parents=True,exist_ok=True)
        OUTPUT.write_bytes(candidate)
        state="CREATED"
    print(state,OUTPUT,"records",len(roundtrip),"bytes",len(candidate))
    print("SCENE player Pawn, camera and Jolt motor preserved; authored model removed")
if __name__=="__main__":
    build()
