#!/usr/bin/env python3
"""Install native source-backed female motion clips and a clearly authored idle."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import zlib
from blake3 import blake3

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.build_native_female_character import BASE,BENCH,SHARED,RIG,PREFIX,pack_listfile,mul

CLIPS={
    "walk_talk_back":("walk_0__talk__neutral_back__01.ycd","walk_0__talk__neutral_back__01"),
    "walk_talk_right":("walk_0__talk__neutral_right__01.ycd","walk_0__talk__neutral_right__01"),
}
SKELETON="characters/humanoid/skeletons/female_base.ymt"

def copy_motion(source: Path,path: str, expected_clip: str):
    source_bytes=source.read_bytes()
    if source_bytes[:4]!=b"NEF8" or struct.unpack_from("<H",source_bytes,6)[0]!=11:
        raise ValueError("Expected native YCD")
    compressed,nbytes=struct.unpack_from("<QQ",source_bytes,16)
    if not 0<compressed<len(source_bytes)-64 or nbytes>32*1024*1024:
        raise ValueError("Invalid YCD metadata size")
    payload=zlib.decompress(source_bytes[-compressed:],-15)
    if len(payload)!=nbytes or blake3(payload).digest()!=source_bytes[32:64]:
        raise ValueError("Invalid YCD source checksum")
    version,clips,table,strings,_,_ = struct.unpack_from("<IIQQQQ",payload,0)
    tracks,frames=struct.unpack_from("<II",payload,64)
    if (version,clips,table,strings,tracks)!=(3,1,48,112,71) or frames<2:
        raise ValueError("Source clip is not compatible with the native 71 joint rig")
    pos=strings+struct.unpack_from("<I",payload,56)[0]
    clip_name=payload[pos:payload.index(b"\x00",pos)].decode("ascii")
    if clip_name!=expected_clip:raise ValueError("Clip name not source verified")
    metadata=json.loads(source_bytes[64:-compressed])
    if metadata.get("entries",[{}])[0].get("name")!=clip_name:
        raise ValueError("Inconsistent original clip metadata")
    metadata["logical_path"]=path
    metadata["authored_by"]="NorthStar verified motion import"
    metadata["entries"]=[{"name":clip_name,
        "dependencies":[{"kind":"skeleton","reference":SKELETON}]}]
    # Keep the native payload, checksum and sampled original animation 100% unchanged.
    result=source_bytes[:64]+json.dumps(metadata,separators=(",",":")).encode()+source_bytes[-compressed:]
    if result[32:64]!=source_bytes[32:64]:raise ValueError("YCD source changed")
    return result,{"clip":clip_name,"source_sha256":hashlib.sha256(source_bytes).hexdigest(),
                   "original_samples_preserved":True,"tracks":tracks,"frames":frames}

def authored_idle():
    joints=decode(RIG.read_bytes()).findall("./Skeleton/Joint")
    if len(joints)!=71:raise ValueError("Expected native female skeleton")
    n=71;frames=91;fps=30.
    keys=bytearray(struct.pack("<"+str(n)+"I",*range(n)))
    for frame in range(frames):
        phase=math.sin(2*math.pi*frame/(frames-1))
        for joint in joints:
            attr=joint.attrib
            pos=tuple(float(attr["t"+k]) for k in "xyz")
            quat=tuple(float(attr["q"+k]) for k in "xyzw")
            scale=tuple(float(attr["s"+k]) for k in "xyz")
            if joint.get("name") in {"Spine1","Spine2","Spine3"}:
                theta=.0035*phase
                quat=mul(quat,(0.,math.sin(theta/2),0.,math.cos(theta/2)))
            if not all(math.isfinite(v) for v in pos+quat+scale):
                raise ValueError("Invalid authored local pose")
            keys.extend(struct.pack("<10f",*pos,*quat,*scale))
    name=b"idle\x00"
    data_start=(112+len(name)+15)&~15
    raw=bytearray(data_start)
    struct.pack_into("<IIQQQQ",raw,0,3,1,48,112,0,data_start)
    raw[112:112+len(name)]=name
    struct.pack_into("<II",raw,64,n,frames)
    struct.pack_into("<ff",raw,72,(frames-1)/fps,fps)
    struct.pack_into("<I",raw,80,1)
    struct.pack_into("<QQ",raw,88,data_start,len(keys))
    raw.extend(keys)
    # Repackage with native YCD header, preserving source rig joint indices.
    blob=pack_listfile(11,bytes(raw),f"{PREFIX}/animations/idle.ycd",
                       "ycd_clip_dictionary")
    return blob,{"clip":"idle","source":"NorthStar authored bind-pose breathing",
                 "frames":frames,"tracks":n,"original_samples_preserved":False}

def save(path,bytes_):
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists() and path.read_bytes()!=bytes_:
        raise FileExistsError("Refusing to overwrite modified animation: "+str(path))
    if not path.exists():path.write_bytes(bytes_)

def install(apply: bool):
    report={"schema":"northstar.female-urban-animation-import.v1","skeleton":SKELETON,
            "source_clips":[],"authored_clips":[],"live_gpu_playback_verified":False}
    for state,(filename,clip) in CLIPS.items():
        data,info=copy_motion(BENCH/filename,f"{PREFIX}/animations/{state}.ycd",clip)
        info["state"]=state
        if apply:save(BASE/"animations"/(state+".ycd"),data)
        report["source_clips"].append(info)
    idle,entry=authored_idle()
    if apply:save(BASE/"animations/idle.ycd",idle)
    entry["state"]="idle"
    report["authored_clips"].append(entry)
    if apply:(BASE/"animation_audit.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    return report

if __name__=="__main__":
    parser=argparse.ArgumentParser();parser.add_argument("--apply",action="store_true")
    a=parser.parse_args();print(json.dumps(install(a.apply),ensure_ascii=False))
