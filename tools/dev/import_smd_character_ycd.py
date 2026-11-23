#!/usr/bin/env python3
"""Convert externally decoded local SMD bone tracks into NorthStar NEF8/YCD.

This does NOT decode Naughty Dog ICE itself. Requires a genuinely animated
SMD export with a skeleton matching the character's own YMT by joint name.
No retargeting, bind-pose animation synthesis, or ICE identity claims.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

from blake3 import blake3

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from native_decoded_tracks_to_ycd import skeleton_names, unpack_nef8

BASE=ROOT/"engine/northstarcpp/resources/sharedAssets/characters"
NODE=re.compile(r'^(\d+)\s+"([^"]+)"\s+(-?\d+)$')
POSE=re.compile(r'^([0-9]+)\s+(.+)$')
SAFE=re.compile(r'^[A-Za-z0-9_-]{1,72}$')

class SmdError(ValueError):
    pass

def parse_smd(path:Path):
    lines=(line.split("//",1)[0].strip()
           for line in path.read_text("utf-8-sig").splitlines())
    records=[line for line in lines if line]
    if not records or records[0]!="version 1":
        raise SmdError("Expected SMD version 1")
    idx=1
    if idx>=len(records) or records[idx]!="nodes":
        raise SmdError("Missing SMD nodes section")
    idx+=1
    names={}
    parents={}
    while idx<len(records) and records[idx]!="end":
        match=NODE.fullmatch(records[idx])
        if match is None:
            raise SmdError("Malformed SMD node "+records[idx])
        bone=int(match[1])
        name=match[2]
        parent=int(match[3])
        if bone in names or name in names.values() or bone>4095:
            raise SmdError("Duplicate/out-of-range SMD bone")
        names[bone]=name
        parents[bone]=parent
        idx+=1
    if not names or idx>=len(records) or records[idx]!="end":
        raise SmdError("Missing SMD node terminator")
    if any(parent!=-1 and parent not in names for parent in parents.values()):
        raise SmdError("SMD parent node missing")
    idx+=1
    if idx>=len(records) or records[idx]!="skeleton":
        raise SmdError("Missing SMD skeleton section")
    idx+=1
    frames=[]
    current=None
    while idx<len(records) and records[idx]!="end":
        entry=records[idx]
        if entry.startswith("time "):
            try: frame=int(entry[5:])
            except ValueError as e:raise SmdError("Invalid SMD time") from e
            if frame!=len(frames):
                raise SmdError("SMD frames must be consecutive and begin at zero")
            current={}
            frames.append(current)
        else:
            match=POSE.fullmatch(entry)
            if not match or current is None:
                raise SmdError("Unexpected SMD pose")
            bone=int(match[1])
            if bone not in names or bone in current:
                raise SmdError("Missing/duplicate SMD joint")
            try: values=tuple(float(x) for x in match[2].split())
            except ValueError as e:raise SmdError("Invalid SMD joint numbers") from e
            if len(values)!=6 or any(not math.isfinite(v) or abs(v)>10000
                                     for v in values):
                raise SmdError("Expected six finite SMD local TR/Euler values")
            current[bone]=values
        idx+=1
    if idx>=len(records) or records[idx]!="end":
        raise SmdError("Missing SMD skeleton terminator")
    if any(set(frame)!=set(names) for frame in frames):
        raise SmdError("Every SMD frame must key exactly the same joints")
    if not 2<=len(frames)<=12000 or len(frames)*len(names)>1500000:
        raise SmdError("Insufficient or excessive SMD samples")
    if idx!=len(records)-1:
        raise SmdError("Unexpected SMD sections after animation")
    return names,parents,frames

def euler_to_quat(x:float,y:float,z:float):
    cx,sx=math.cos(x/2),math.sin(x/2)
    cy,sy=math.cos(y/2),math.sin(y/2)
    cz,sz=math.cos(z/2),math.sin(z/2)
    q=(sx*cy*cz-cx*sy*sz,
       cx*sy*cz+sx*cy*sz,
       cx*cy*sz-sx*sy*cz,
       cx*cy*cz+sx*sy*sz)
    norm=math.sqrt(sum(v*v for v in q))
    return tuple(v/norm for v in q)

def build(smd:Path,slug:str,clip:str,fps:float,loop:bool):
    if not SAFE.fullmatch(slug) or not SAFE.fullmatch(clip):
        raise SmdError("Invalid character or animation name")
    if not 1<=fps<=240 or not math.isfinite(fps):
        raise SmdError("Invalid animation sample frequency")
    source=smd.resolve()
    if not source.is_file() or source.suffix.lower()!=".smd":
        raise SmdError("Expected genuine externally decoded .smd")
    names,parents,frames=parse_smd(source)
    rig=BASE/slug/"models"/(slug+".ymt")
    if not rig.is_file():raise SmdError("Character target YMT missing")
    target_names=skeleton_names(rig)
    target={name:i for i,name in enumerate(target_names)}
    unmapped=set(names.values())-target.keys()
    if unmapped:
        raise SmdError("Source SMD bones are not native to target YMT: "+
                       ", ".join(sorted(unmapped)[:8]))
    joints=ET.fromstring(unpack_nef8(rig)).findall("./Skeleton/Joint")
    hierarchy={int(j.get("index")):int(j.get("parent_index")) for j in joints}
    for bone,parent in parents.items():
        actual=hierarchy[target[names[bone]]]
        actual_parent=target[names[parent]] if parent!=-1 else -1
        if actual!=actual_parent:
            raise SmdError("SMD and YMT parent hierarchy mismatch: "+names[bone])
    # Exact names and parent links only; no fuzzy binding or retargeting.
    ordered=sorted(names, key=lambda bone:target[names[bone]])
    tracks=len(ordered)
    nframes=len(frames)
    joint_ids=[target[names[bone]] for bone in ordered]
    buf=bytearray(struct.pack("<"+str(tracks)+"I",*joint_ids))
    dynamic=False
    first={}
    for fi,frame in enumerate(frames):
        for bone in ordered:
            tx,ty,tz,rx,ry,rz=frame[bone]
            value=(tx,ty,tz,*euler_to_quat(rx,ry,rz),1.0,1.0,1.0)
            if fi==0:first[bone]=value
            elif any(abs(a-b)>1e-5 for a,b in zip(value,first[bone])):
                dynamic=True
            buf.extend(struct.pack("<10f",*value))
    if not dynamic:
        raise SmdError("SMD contains no animated joint motion")
    name=clip.encode("ascii")+b"\0"
    strings=112
    payload=(strings+len(name)+15)&~15
    body=bytearray(payload)
    struct.pack_into("<IIQQQQ",body,0,3,1,48,strings,0,payload)
    body[strings:strings+len(name)]=name
    struct.pack_into("<II",body,48+16,tracks,nframes)
    struct.pack_into("<ff",body,48+24,(nframes-1)/fps,fps)
    struct.pack_into("<I",body,48+32,int(loop))
    struct.pack_into("<QQ",body,48+40,payload,len(buf))
    body.extend(buf)
    if len(body)>64*1024*1024:
        raise SmdError("Uncompressed YCD too large")
    plain=bytes(body)
    packed=zlib.compress(plain,level=9,wbits=-15)
    meta={
        "schema":"newengine.asset.list_file.header_metadata",
        "logical_path":f"characters/{slug}/animations/{clip}.ycd",
        "content_kind":"ycd_clip_dictionary",
        "authored_by":"NorthStarCpp native SMD-to-YCD compiler",
        "source_format":"SMD",
        "source_sha256":hashlib.sha256(source.read_bytes()).hexdigest(),
        "joint_binding":"exact_YMT_joint_names",
        "rotation_encoding":"SMD_euler_XYZ_local_radians",
        "scale_encoding":"unit_SMD_has_no_scale",
        "entries":[{"name":clip,"dependencies":[{"kind":"skeleton",
            "reference":f"characters/{slug}/models/{slug}.ymt"}]}]
    }
    header=bytearray(64)
    header[:4]=b"NEF8"
    struct.pack_into("<BBHHHIQQ",header,4,2,6,11,7,2,1,len(packed),len(plain))
    header[32:64]=blake3(plain).digest()
    ycd=bytes(header)+json.dumps(meta,separators=(",",":")).encode()+packed
    # Independent roundtrip verification
    zipped,uncompressed=struct.unpack_from("<QQ",ycd,16)
    redecoded=zlib.decompress(ycd[-zipped:],-15)
    if uncompressed!=len(redecoded) or redecoded!=plain:
        raise SmdError("YCD payload roundtrip mismatch")
    return ycd,{"character":slug,"clip":clip,"frames":nframes,
                "joint_tracks":tracks,"fps":fps,"sha256":hashlib.sha256(ycd).hexdigest()}

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--input",type=Path,required=True)
    parser.add_argument("--character",choices=("ellie","isaac"),required=True)
    parser.add_argument("--clip",required=True)
    parser.add_argument("--fps",type=float,default=30.0)
    parser.add_argument("--no-loop",action="store_true")
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    try:
        data,info=build(args.input,args.character,args.clip,args.fps,not args.no_loop)
        destination=BASE/args.character/"animations"/(args.clip+".ycd")
        if destination.exists() and destination.read_bytes()!=data:
            raise SmdError("Refusing to overwrite modified YCD")
        if args.apply:
            if not destination.exists():destination.write_bytes(data)
            catalog=destination.with_name("animations.xml")
            tree=ET.parse(catalog)
            root=tree.getroot()
            previous=[item for item in root.findall("Animation") if
                      item.get("name")==args.clip]
            if previous:
                if len(previous)!=1 or previous[0].get("source")!=args.clip+".ycd":
                    raise SmdError("Conflicting YCD clip registration")
            else:
                ET.SubElement(root,"Animation",name=args.clip,
                              source=args.clip+".ycd",clip=args.clip)
                ET.indent(tree,space="  ")
                tree.write(catalog,encoding="utf-8",xml_declaration=True)
        print(json.dumps({"status":"INSTALLED" if args.apply else "VALIDATED",
                          **info},indent=2))
    except (SmdError,OSError,ValueError,KeyError) as e:
        print("SMD-to-YCD conversion failed:",str(e),file=sys.stderr)
        return 2
    return 0

if __name__=="__main__":
    raise SystemExit(main())
