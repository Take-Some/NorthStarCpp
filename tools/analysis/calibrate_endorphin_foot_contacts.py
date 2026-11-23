#!/usr/bin/env python3
"""Offline frame markers from imported YCD ankle trajectories.

This calibrates *candidate* contact phases against the actual keyed skeleton
and the authored actor-yaw turn window. It does not observe Jolt ground
contacts; native heel/toe probes remain authoritative for real support.

Usage:
  python tools/analysis/calibrate_endorphin_foot_contacts.py --output out/build/foot_candidates.xml
"""
from __future__ import annotations
import argparse
import csv
import math
from pathlib import Path
import statistics
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.rig_abi_inspect import xyz_matrix,matmul

ASSETS=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby"
def decode_nef8(path):
    raw=path.read_bytes()
    if raw[:4]!=b"NEF8":
        raise ValueError(f"Not a NEF8 resource: {path}")
    length=struct.unpack_from("<Q",raw,16)[0]
    return zlib.decompress(raw[-length:],-15)

def load_skeleton():
    root=ET.fromstring(decode_nef8(ASSETS/"models/abby.ymt"))
    return [dict(name=j.get("name"),parent=int(j.get("parent_index")),
        pos=tuple(float(j.get("t"+c)) for c in "xyz"),
        rot=tuple(float(j.get("q"+c)) for c in "xyzw"))
        for j in root.iter("Joint")]

def load_clips():
    data=decode_nef8(ASSETS/"animations/mm-explore.ycd")
    version,count,table,strings,payload=struct.unpack_from("<IIQQQ",data)
    if version not in (2,3):
        raise ValueError("Unsupported YCD binary")
    result={}
    for i in range(count):
        row=table+i*64
        off=struct.unpack_from("<I",data,row+8)[0]
        name=data[strings+off:strings+off+160].split(bytes([0]))[0].decode()
        tracks,frames=struct.unpack_from("<II",data,row+16)
        duration,rate=struct.unpack_from("<ff",data,row+24)
        start=struct.unpack_from("<Q",data,row+40)[0]
        ids=struct.unpack_from("<"+str(tracks)+"I",data,start)
        result[name]=(data,frames,rate,start,tracks,
                      {joint:tid for tid,joint in enumerate(ids)})
    return result

def ankle_positions(joints,clip,ankle,turn,offset=(0.,0.,0.)):
    raw,frames,fps,start,tracks,lookup=clip
    index=next(i for i,j in enumerate(joints) if j["name"]==ankle)
    chain=[]
    while index>=0:
        chain.append(index)
        index=joints[index]["parent"]
    chain.reverse()
    begin=float(turn["turnBegin"])
    end=float(turn["turnEnd"])
    degrees=float(turn["turnDegrees"])
    positions=[]
    for frame in range(frames):
        transform=None
        for joint_id in chain:
            joint=joints[joint_id]
            tid=lookup.get(joint_id)
            if tid is None:
                pos,rot=joint["pos"],joint["rot"]
            else:
                v=struct.unpack_from("<10f",raw,
                        start+4*tracks+40*(frame*tracks+tid))
                pos,rot=v[:3],v[3:7]
            local=xyz_matrix(pos,rot)
            transform=local if transform is None else matmul(local,transform)
        x=offset[0]*transform[0][0]+offset[1]*transform[1][0]+offset[2]*transform[2][0]+transform[3][0]
        y=offset[0]*transform[0][1]+offset[1]*transform[1][1]+offset[2]*transform[2][1]+transform[3][1]
        z=offset[0]*transform[0][2]+offset[1]*transform[1][2]+offset[2]*transform[2][2]+transform[3][2]
        second=frame/fps
        phase=max(0.,min(1.,(second-begin)/(end-begin)))
        phase=phase*phase*(3-2*phase)
        yaw=math.radians(degrees)*phase
        positions.append((math.cos(yaw)*x+math.sin(yaw)*z,
                          y,-math.sin(yaw)*x+math.cos(yaw)*z))
    return positions

def contact_events(positions,side,fps,tip_positions=None):
    # Both YCD heel and toe trajectories participate in the candidate
    # contact classifier. A single planted sole point can support the foot.
    if tip_positions is not None:
        assert len(positions)==len(tip_positions)
        speed_heel=[0.]+[math.hypot(positions[i][0]-positions[i-1][0],
                         positions[i][2]-positions[i-1][2])*fps
                         for i in range(1,len(positions))]
        speed_toe=[0.]+[math.hypot(tip_positions[i][0]-tip_positions[i-1][0],
                         tip_positions[i][2]-tip_positions[i-1][2])*fps
                         for i in range(1,len(positions))]
        positions=[(0.,min(h[1],t[1]),0.) for h,t in zip(positions,tip_positions)]
        sole_speed=[min(h,t) for h,t in zip(speed_heel,speed_toe)]
    else:
        sole_speed=None
    # Foot-speed classification uses a robust 3-frame median. A 2-frame
    # release/3-frame replant hysteresis prevents single-frame chatter.
    speed=[0.]+[math.hypot(positions[i][0]-positions[i-1][0],
                         positions[i][2]-positions[i-1][2])*fps
                   for i in range(1,len(positions))]
    if sole_speed is not None:speed=sole_speed
    smooth=[statistics.median(speed[max(1,i-1):min(len(speed),i+2)]
                or [speed[i]]) for i in range(len(speed))]
    min_height=min(p[1] for p in positions)
    events=[(0,side,"plant")]
    planted=True
    last_event=-4
    for i in range(1,len(speed)-3):
        if i-last_event<3:
            continue
        if planted:
            if (all(v>.42 for v in smooth[i:i+2]) or
                all(p[1]>min_height+.06 for p in positions[i:i+2])):
                events.append((i,side,"lift"))
                planted=False
                last_event=i
        elif (all(v<.23 for v in smooth[i:i+3]) and
              all(p[1]<min_height+.055 for p in positions[i:i+3])):
            events.append((i,side,"plant"))
            planted=True
            last_event=i
    return events

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--output",required=True,type=Path)
    parser.add_argument("--csv",type=Path,
        help="Optional frame-by-frame measured YCD heel/toe trajectories")
    parser.add_argument("--include-gait",action="store_true",
        help="Also analyse walk/run/sprint directional loop clips")
    args=parser.parse_args()
    joints=load_skeleton()
    clips=load_clips()
    manifest=ET.parse(ASSETS/"animations/animations.xml")
    gait_roles={"walk","run","sprint","walk_backward","run_backward",
                "walk_strafe_left","walk_strafe_right",
                "run_strafe_left","run_strafe_right"}
    authored=[node.attrib.copy() for node in manifest.getroot().findall("Animation")
              if node.get("turnDegrees") is not None or
                 (args.include_gait and node.get("name") in gait_roles)]
    for node in authored:
        node.setdefault("turnBegin","0")
        node.setdefault("turnEnd","1")
        node.setdefault("turnDegrees","0")
    root=ET.Element("FootContacts",version="1")
    total=0
    rows_csv=[]
    for item in authored:
        name=item["clip"]
        clip=clips[name]
        rows=[]
        for side in ["left","right"]:
            heel=ankle_positions(joints,clip,side[0]+"_ankle",item,
                                 offset=(0.,-.04,-.11))
            toe=ankle_positions(joints,clip,side[0]+"_ankle",item,
                                offset=(0.,-.04,.16))
            # The physics-authoritative Pawn translates during a gait loop.
            # Add nominal actor travel to the keyed sole trajectory to
            # identify stationary world contacts, not treadmill motion.
            role=item.get("name","")
            speed=(4.44 if role=="sprint" else
                   2.95 if role.startswith("run") else 1.48)
            vx=(-speed if role.endswith("strafe_left") else
                 speed if role.endswith("strafe_right") else 0.)
            vz=(-speed if role.endswith("backward") else speed)
            if "strafe_" in role:vz=0.
            if role in gait_roles:
                def add_motor(positions):
                    return [(xyz[0]+vx*i/clip[2],xyz[1],
                             xyz[2]+vz*i/clip[2])
                            for i,xyz in enumerate(positions)]
                heel=add_motor(heel)
                toe=add_motor(toe)
            rows+=contact_events(heel,side,clip[2],tip_positions=toe)
            for i,(h,t) in enumerate(zip(heel,toe)):
                rows_csv.append([name,side,i,round(i/clip[2],5),
                    *(round(x,5) for x in h),*(round(x,5) for x in t)])
        rows.sort(key=lambda e:e[0])
        e=ET.SubElement(root,"Clip",name=name)
        for frame,side,phase in rows:
            ET.SubElement(e,"Event",frame=str(frame),chain=side,phase=phase)
        total+=len(rows)
        print(name,"frames",clip[1],"markers",len(rows))
    ET.indent(root,space="  ")
    output=args.output
    output.parent.mkdir(parents=True,exist_ok=True)
    ET.ElementTree(root).write(output,encoding="utf-8",xml_declaration=True)
    if args.csv:
        args.csv.parent.mkdir(parents=True,exist_ok=True)
        with args.csv.open("w",newline="",encoding="utf-8") as output_csv:
            writer=csv.writer(output_csv)
            writer.writerow(["clip","foot","frame","seconds",
                             "heel_x","heel_y","heel_z",
                             "toe_x","toe_y","toe_z"])
            writer.writerows(rows_csv)
        print("FRAMES",len(rows_csv),"CSV",args.csv)
    print("MARKERS",total,"CLIPS",len(authored),"OUTPUT",output)
if __name__=="__main__":
    main()
