#!/usr/bin/env python3
"""Bake ORIGINAL NorthStar Endorphin get-up YCD clips against Abby's YMT.

These four clips are authored procedural recovery animations, not original
Naughty Dog animations. Every key is generated in local skeleton space.
Jolt remains authoritative until the final validated motor-handoff frame.
"""
from __future__ import annotations
import argparse
import json
import math
import os
from pathlib import Path
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from tools.dev import author_character_ycd as writer
from tools.dev.character_motion_solver import Rig,euler,edit_elbow_world,edit_shoulder_world

BASE=Path(__file__).resolve().parents[2]/"engine/northstarcpp/resources/sharedAssets"
OUT=BASE/"characters/abby/animations"
ROLES=("getup_front","getup_back","getup_left","getup_right")
FRAMES=73 # 30Hz; 2.4 seconds; no loop
def curve(t,keys):
    if t<=keys[0][0]:return keys[0][1]
    for (x0,y0),(x1,y1) in zip(keys,keys[1:]):
        if t<=x1:
            u=max(0.,min(1.,(t-x0)/(x1-x0)))
            u=u*u*(3.-2.*u)
            return y0+(y1-y0)*u
    return keys[-1][1]

def getup_pose(rig:Rig,name:str,frame:int,frames:int):
    """5-stage prone, braced hands, kneeling, crouched, standing.
    Native rig +Z is vertical; original YMT root rotates into world +Y.
    """
    t=frame/(frames-1)
    front=name=="getup_front"
    back=name=="getup_back"
    side=1. if name=="getup_left" else -1. if name=="getup_right" else 0.
    forward=1. if front else -1. if back else .45
    edits={}
    def edit(j,xyz=(0.,0.,0.),rot=(0.,0.,0.)):
        if j in rig.index:
            edits[j]=(xyz,euler(*rot))
    crouch=curve(t,[(0,1),(.24,.95),(.48,.70),(.72,.27),(.92,0),(1,0)])
    extension=curve(t,[(0,1),(.22,.94),(.44,.67),(.68,.25),(.94,0),(1,0)])
    prone=curve(t,[(0,1),(.18,1),(.36,.45),(.54,.06),(.76,0),(1,0)])
    hand_support=curve(t,[(0,.25),(.18,1),(.39,.92),(.60,.25),(.78,0),(1,0)])
    knee_support=curve(t,[(0,.15),(.22,.42),(.45,1),(.72,.36),(.92,0),(1,0)])
    pelvis_down=-.54*prone-.25*(crouch-prone)
    edit("pelvis",(side*.03*prone,0.,pelvis_down),
         (forward*.19*crouch,side*.18*extension,side*.34*prone))
    edit("spinea",rot=(forward*.78*prone+.23*forward*crouch,side*.09*extension,side*.22*prone))
    edit("spineb",rot=(-.23*forward*prone-.07*forward*crouch,0.,-.12*side*prone))
    edit("spinec",rot=(.09*forward*prone,0.,-.12*side*prone))
    edit("neck",rot=(-.11*forward*prone,0.,0.))
    edit("heada",rot=(-.13*forward*prone,0.,0.))
    for side_name,side_sign in (("l",1.),("r",-1.)):
        edit_shoulder_world(rig,edits,side_name,
                            (-.62 if front else .25)*hand_support)
        edit_elbow_world(rig,edits,side_name,.60*hand_support+.23*knee_support)
        # Keep fully planted feet during stand-up and late crouch.
        # IK targets are the native YMT world ankle locations.
        if t>=.66:
            goal=rig.rest_pos[rig.index[side_name+"_ankle"]]
            try:rig.solve_leg(edits,side_name,goal)
            except ValueError:
                edit(side_name+"_upper_leg",rot=(.19*knee_support,0.,side*.08))
                edit(side_name+"_knee",rot=(-.26*knee_support,0.,0.))
        else:
            edit(side_name+"_upper_leg",rot=(.36*forward*knee_support,0.,side*.07*prone))
            edit(side_name+"_knee",rot=(-.62*knee_support,0.,0.))
    return edits

def pack_original(role:str,rig:Rig)->bytes:
    old=writer.ik_pose
    try:
        writer.ik_pose=getup_pose
        encoded=writer.compile_clip(rig,"abby",role,FRAMES,False)
    finally:
        writer.ik_pose=old
    packed,unpacked=struct.unpack_from("<QQ",encoded,16)
    meta=json.loads(encoded[64:-packed].decode("utf8"))
    meta["source_format"]="northstar.authored.procedural-getup.v1"
    meta["authored_by"]="NorthStarCpp Endorphin procedural recovery"
    meta["source_game_animation"]=False
    meta["foot_contact"]="grounded_during_final_crouch_and_stand"
    meta["root_motion"]="in_place_with_physics_world_attachment"
    meta["phase_markers"]={"blend_end_frame":10,"motor_handoff_frame":71}
    middle=json.dumps(meta,separators=(",",":")).encode("utf8")
    result=encoded[:64]+middle+encoded[-packed:]
    assert len(result)>=64 and result[:4]==b"NEF8"
    return result

def run(apply:bool):
    rig=Rig("abby")
    for role in ROLES:
        asset=pack_original(role,rig)
        target=OUT/(role+".ycd")
        if target.exists() and target.read_bytes()!=asset:
            raise FileExistsError("Refusing to overwrite an edited recovery asset: "+str(target))
        if apply and not target.exists():
            target.parent.mkdir(parents=True,exist_ok=True)
            with target.open("xb") as f:f.write(asset)
        print("INSTALLED" if apply else "DRY_RUN",
              role,len(asset),"bytes; NorthStar-authored; 73 frames")
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    run(args.apply)
