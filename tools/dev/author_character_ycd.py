#!/usr/bin/env python3
"""Author character-local NorthStar NEF8/YCD locomotion from each YMT rig.

These are ORIGINAL NORTHSTAR-AUTHORED procedural motions, NOT Naughty Dog ICE
decodes and NOT Abby retargets. Bake complete local TRS keys; maintain root
in place for Jolt CharacterMotor. No original game animation samples used.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zlib
from blake3 import blake3
from tools.dev.retarget_nightcity_npc_ycd import SHARED
from tools.dev.character_motion_solver import Rig, pose as ik_pose, mul

FPS=30
CLIPS={
    "idle":(91,True),
    "walk":(31,True),
    "run":(23,True),
    "sprint":(19,True),
    "walk_backward":(35,True),
    "run_backward":(25,True),
    "walk_strafe_left":(31,True),
    "walk_strafe_right":(31,True),
    "run_strafe_left":(23,True),
    "run_strafe_right":(23,True),
    "jump":(25,False),
    "fall":(37,True),
    "land_soft":(16,False),
    "land_medium":(19,False),
    "land_hard":(23,False),
    "crouch_idle":(91,True),
}
TRACKS=(
    "root","pelvis","spinea","spineb","spinec","spined","neck","heada",
    "l_clavicle","r_clavicle","l_shoulder","r_shoulder",
    "l_elbow","r_elbow","l_wrist","r_wrist",
    "l_palm","r_palm","l_upper_leg","r_upper_leg",
    "l_knee","r_knee","l_ankle","r_ankle","l_ball","r_ball",
    "l_toe","r_toe","l_heel","r_heel",
)
def compile_clip(rig,slug,name,frames,loop):
    bone_ids={record[0]:i for i,record in enumerate(rig.joints)}
    missing=set(TRACKS)-set(bone_ids)
    if missing:raise ValueError(slug+" missing YMT joints: "+str(sorted(missing)))
    order=[(bone_ids[n],n) for n in TRACKS]
    n=len(order)
    keys=bytearray(struct.pack("<"+str(n)+"I",*(i for i,_ in order)))
    for frame in range(frames):
        changes=ik_pose(rig,name,frame,frames)
        for idx,joint in order:
            _,pos,quat,scale=rig.joints[idx]
            delta,drotation=changes.get(joint,((0.,0.,0.),(0.,0.,0.,1.)))
            output_pos=tuple(pos[i]+delta[i] for i in range(3))
            output_q=mul(quat,drotation)
            mag=math.sqrt(sum(v*v for v in output_q))
            output_q=tuple(v/mag for v in output_q)
            values=(*output_pos,*output_q,*scale)
            if not all(math.isfinite(v) for v in values):
                raise ValueError("Nonfinite generated TRS "+name+"/"+joint)
            keys.extend(struct.pack("<10f",*values))
    text=name.encode("ascii")+b"\0"
    string_off=112
    data_off=(string_off+len(text)+15)&~15
    raw=bytearray(data_off)
    struct.pack_into("<IIQQQQ",raw,0,3,1,48,string_off,0,data_off)
    raw[string_off:string_off+len(text)]=text
    struct.pack_into("<II",raw,48+16,n,frames)
    struct.pack_into("<ff",raw,48+24,(frames-1)/FPS,FPS)
    struct.pack_into("<I",raw,48+32,int(loop))
    struct.pack_into("<QQ",raw,48+40,data_off,len(keys))
    raw.extend(keys)
    plain=bytes(raw)
    zipped=zlib.compress(plain,level=9,wbits=-15)
    meta={"schema":"newengine.asset.list_file.header_metadata",
          "logical_path":f"characters/{slug}/animations/{name}.ycd",
          "content_kind":"ycd_clip_dictionary",
          "authored_by":"NorthStarCpp character animation authoring",
          "source_format":"northstar.authored.ik-curves.v3",
          "arm_solver":"world_sagittal_and_adduction_v3",
          "foot_solver":"world_space_two_bone_ik",
          "foot_contact":"grounded_level_sole",
          "source_game_animation":False,
          "root_motion":"in_place",
          "entries":[{"name":name,"dependencies":[{"kind":"skeleton",
                "reference":f"characters/{slug}/models/{slug}.ymt"}]}]}
    header=bytearray(64)
    header[:4]=b"NEF8"
    struct.pack_into("<BBHHHIQQ",header,4,2,6,11,7,2,1,len(zipped),len(plain))
    header[32:64]=blake3(plain).digest()
    result=bytes(header)+json.dumps(meta,separators=(",",":")).encode("utf8")+zipped
    check=zlib.decompress(result[-len(zipped):],-15)
    if check!=plain or blake3(check).digest()!=header[32:64]:
        raise ValueError("Failed binary NEF8/YCD roundtrip")
    return result

def generate(slug,apply):
    rig=Rig(slug)
    package=SHARED/slug/"animations"
    outputs={name:compile_clip(rig,slug,name,*spec) for name,spec in CLIPS.items()}
    originals={}
    for name,data in outputs.items():
        destination=package/(name+".ycd")
        if not destination.exists() or destination.read_bytes()==data:continue
        previous=destination.read_bytes()
        if previous[:4]!=b"NEF8":
            raise ValueError("Not a NorthStar-authored YCD: "+str(destination))
        zipped,length=struct.unpack_from("<QQ",previous,16)
        if not (0<zipped<len(previous)-64 and length<65_000_000):
            raise ValueError("Invalid pre-existing YCD")
        old_meta=json.loads(previous[64:-zipped].decode("utf8"))
        old_data=zlib.decompress(previous[-zipped:],-15)
        if (len(old_data)!=length or
            blake3(old_data).digest()!=previous[32:64] or
            old_meta.get("logical_path")!=f"characters/{slug}/animations/{name}.ycd" or
            old_meta.get("source_format") not in (
                "northstar.authored.curves.v1","northstar.authored.ik-curves.v2",
                "northstar.authored.ik-curves.v3")):
            raise ValueError("Refusing to overwrite modified/foreign YCD: "+str(destination))
        originals[name]=(previous,old_meta["source_format"])
    if apply:
        # Reproducible backups stay OUTSIDE sharedAssets and never enter runtime.
        for name,(data,version) in originals.items():
            if version=="northstar.authored.ik-curves.v3":continue
            backup_group=("original_v1" if version=="northstar.authored.curves.v1" else "arm_pose_v2")
            backup=SHARED.parents[4]/"out/character_motion_qa"/backup_group/slug/(name+".ycd")
            backup.parent.mkdir(parents=True,exist_ok=True)
            if backup.exists() and backup.read_bytes()!=data:
                raise FileExistsError("Original animation backup changed: "+str(backup))
            if not backup.exists():backup.write_bytes(data)
        for name,data in outputs.items():
            destination=package/(name+".ycd")
            if destination.exists() and destination.read_bytes()==data:continue
            temp=destination.with_suffix(".ycd.partial")
            try:
                temp.write_bytes(data)
                if temp.read_bytes()!=data:raise IOError("Staging mismatch")
                os.replace(temp,destination)
            finally:temp.unlink(missing_ok=True)
        catalog=package/"animations.xml"
        tree=ET.parse(catalog)
        root=tree.getroot()
        for role in CLIPS:
            item=[a for a in root.findall("Animation") if a.get("name")==role]
            if item:
                if len(item)!=1 or item[0].get("source")!=role+".ycd":
                    raise ValueError("Conflicting animation role: "+role)
            else:
                ET.SubElement(root,"Animation",name=role,
                              source=role+".ycd",clip=role)
        ET.indent(tree,space="  ")
        tree.write(catalog,encoding="utf8",xml_declaration=True)
        profile=SHARED/slug/"character.xml"
        tree=ET.parse(profile)
        states=tree.getroot().find("States")
        if states is None:states=ET.SubElement(tree.getroot(),"States")
        states.attrib.update({"idle":"idle","walking":"walk","running":"run",
            "sprinting":"sprint","jumping":"jump","falling":"fall",
            "landingSoft":"land_soft","landingMedium":"land_medium",
            "landingHard":"land_hard","crouching":"crouch_idle"})
        ET.indent(tree,space="  ")
        tree.write(profile,encoding="utf8",xml_declaration=True)
        descriptor=SHARED/slug/(slug+".character.json")
        obj=json.loads(descriptor.read_text("utf8"))
        obj["animations"]=[{"state":n,
            "source":f"characters/{slug}/animations/{n}.ycd",
            "clip":n} for n in CLIPS]
        descriptor.write_text(json.dumps(obj,indent=2)+"\n",encoding="utf8")
    print("INSTALLED" if apply else "DRY_RUN",slug,len(outputs),
          "native authored YCD clips",sum(len(x) for x in outputs.values()),
          "bytes; origin=NorthStar-authored, not extracted ICE",flush=True)

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--character",choices=("abby","ellie","isaac","all"),default="all")
    ap.add_argument("--obstacle-brace",action="store_true")
    args=ap.parse_args()
    if args.obstacle_brace:
        characters=("abby","ellie","isaac") if args.character=="all" else (args.character,)
        for slug in characters:
            name="obstacle_brace"
            data=compile_clip(Rig(slug),slug,name,11,False)
            target=SHARED/slug/"animations"/(name+".ycd")
            if args.apply:
                if target.exists() and target.read_bytes()!=data:
                    raise FileExistsError("Obstacle brace clip already differs: "+str(target))
                if not target.exists():
                    with target.open("xb") as output:
                        output.write(data)
            print("INSTALLED" if args.apply else "DRY_RUN",slug,name,len(data),"bytes")
        return
    if args.character=="abby":
        ap.error("Abby supports only --obstacle-brace")
    for slug in (("ellie","isaac") if args.character=="all" else (args.character,)):
        generate(slug,args.apply)
if __name__=="__main__":main()
