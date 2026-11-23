#!/usr/bin/env python3
"""Author NorthStar-native 71-joint humanoid pistol grip and idle foot contacts.

Grip is a provisional rig-specific calibration; the existence of an XML
profile does not prove full ADS mesh/weapon visual alignment.
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
BASE=SHARED/"characters/humanoid/variants/female_urban_01/animations"
RIG=SHARED/"characters/humanoid/skeletons/female_base.ymt"
FINGERS={
    "Thumb":("InHandThumb","HandThumb1","HandThumb2"),
    "Index":("HandIndex1","HandIndex2","HandIndex3"),
    "Middle":("HandMiddle1","HandMiddle2","HandMiddle3"),
    "Ring":("HandRing1","HandRing2","HandRing3"),
    "Pinky":("HandPinky1","HandPinky2","HandPinky3")
}
# A bounded, explicitly author-controlled initial finger pose. Different
# hands use opposite local-Y bend signs; acceptance needs GPU screenshots.
ANGLES={
    "right":{"Thumb":(-8,12,8),"Index":(2,5,2),
             "Middle":(50,45,25),"Ring":(55,48,28),"Pinky":(60,48,28)},
    "left":{"Thumb":(-8,-14,-10),"Index":(-50,-48,-25),
            "Middle":(-50,-45,-25),"Ring":(-55,-48,-28),"Pinky":(-60,-48,-28)}
}

def generate():
    rig=decode(RIG.read_bytes()).findall("./Skeleton/Joint")
    names={j.attrib["name"] for j in rig}
    if len(rig)!=71 or not {"WeaponRight","WeaponLeft","RightHand","LeftHand"}.issubset(names):
        raise ValueError("Invalid native female grip rig")
    x=ET.Element("NorthStarWeaponGrips",version="1",source="NorthStar female humanoid",
                 coordinate_space="local_joint_delta_degrees",stage="gpu_visual_review_required")
    profile=ET.SubElement(x,"Profile",{
        "class":"pistol","support_offset":"0.03 -0.02 0.02",
        "primary_grip":"0 0 0","support_grip":"-0.055 -0.030 0.012",
        "rear_sight":"0 0.09189 -0.020","front_sight":"0 0.09189 0.178",
        "sight_eye_distance":"0.295","ads_elbow_outward_bias":"0.18",
        "ads_elbow_drop_bias":"0.27","ads_support_hand_stiffness":"1.20",
        "ads_forearm_visibility_guard":"0.150"
    })
    affected=set()
    for side in ("right","left"):
        hand=ET.SubElement(profile,"Hand",{
            "side":side,
            "wrist_offset":"-0.032 -0.008 -0.068" if side=="right" else "0.028 -0.018 -0.054",
            "socket_offset":"-0.032 -0.008 -0.025447" if side=="right" else "0.028 -0.018 -0.011447"
        })
        prefix="Right" if side=="right" else "Left"
        for finger,segments in FINGERS.items():
            for i,(fragment,angle) in enumerate(zip(segments,ANGLES[side][finger])):
                name=prefix+fragment
                if finger=="Thumb" and i==0:name=prefix+"InHandThumb"
                if name not in names or name in affected:
                    raise ValueError("Invalid or duplicate mapped finger bone: "+name)
                affected.add(name)
                ET.SubElement(hand,"Joint",name=name,x="0",y=str(angle),z="0")
    if len(affected)!=30:raise ValueError("Must bind all 30 finger channels")
    ET.indent(x,space="  ")
    grip=ET.tostring(x,encoding="utf-8",xml_declaration=True)+b"\n"
    idle=ET.Element("FootContacts",version="1")
    e=ET.SubElement(idle,"Clip",name="idle")
    for side in ("left","right"):
        ET.SubElement(e,"Event",frame="0",chain=side,phase="plant")
    ET.indent(idle,space="  ")
    contacts=ET.tostring(idle,encoding="utf-8",xml_declaration=True)+b"\n"
    return grip,contacts

def write(apply):
    grip,contacts=generate()
    dests=[(BASE/"weapon_grips.xml",grip),(BASE/"idle.ycd.contacts.xml",contacts)]
    if apply:
        BASE.mkdir(parents=True,exist_ok=True)
        for path,payload in dests:
            if path.exists() and path.read_bytes()!=payload:
                raise FileExistsError("Refusing to replace edited rig profile: "+str(path))
            if not path.exists():path.write_bytes(payload)
    return {"profile":"characters/humanoid/variants/female_urban_01/animations/weapon_grips.xml",
            "finger_bones":30,"feet_idle_planted":2,"gpu_visual_alignment_verified":False}

if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--apply",action="store_true")
    a=p.parse_args();print(json.dumps(write(a.apply)))
