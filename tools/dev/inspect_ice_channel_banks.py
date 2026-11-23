#!/usr/bin/env python3
"""Verify source ANIM/ICE/ANIM_RAWCHANNELS links and inspect channel tables.

Structural decoder research only. Never fabricates bone TRS or emits YCD.
Outputs source-neutral metadata to out/tlou2_native/codec_structure.json.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from native_pak import NaughtyDogPak
from native_ice_header import parse_header

BANKS=[
    ("ellie","sp-common","anim-ellie-player-mm-explore.pak",(
        "ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw",
        "ellie-mm-explore-run-loop-fw","ellie-mm-explore-sprint-loop-fw")),
    ("isaac_scene","world-forward-base","anim-fob-finding-isaac.pak",(
        "fob-finding-isaac-isaac-torture-idle--male",))
]
def inspect(owner,bank_name,pak_name,names):
    pak=ROOT/"out/tlou2_native/extracted"/bank_name/pak_name
    source=NaughtyDogPak(pak)
    records={e["name"]:e for e in source.typed("ANIM")}
    observations=[]
    for name in names:
        if name not in records:raise KeyError("Source ANIM missing: "+name)
        offset=records[name]["offset"]
        ice_start=source.pointer(offset+56)
        channels=source.pointer(offset+64)
        if ice_start<0 or channels<0 or channels+128>len(source.data):
            raise ValueError("Invalid PAK data pointer: "+name)
        size=struct.unpack_from("<I",source.data,ice_start+8)[0]
        if size<64 or ice_start+size>len(source.data):
            raise ValueError("Invalid ICE source extent: "+name)
        blob=source.data[ice_start:ice_start+size]
        header=parse_header(blob)
        sets=struct.unpack_from("<I",source.data,channels)[0]
        if not 1<=sets<=64:raise ValueError("Invalid RAWCHANNELS set count "+name)
        pointers=[]
        # Seven- and six-set variants use different bank layouts; only the
        # six-set table at +0x48..+0x70 has been observed in this game build.
        if sets==6:
            starts=[struct.unpack_from("<Q",source.data,channels+72+8*i)[0]
                    for i in range(sets)]
            if any(p<=0 or p>=len(source.data) or p%8 for p in starts):
                raise ValueError("Invalid/unaligned RAWCHANNELS table "+name)
            pointers=[{"index":i,"source_offset":p,
                       "bytes_until_next":(starts[i+1]-p) if i<sets-1 else None}
                      for i,p in enumerate(starts)]
            if any(item["bytes_until_next"] is not None and
                   item["bytes_until_next"]<=0 for item in pointers):
                raise ValueError("Unordered RAWCHANNELS pointers "+name)
        observations.append({
            "owner":owner,"clip":name,"bank":pak_name,
            "original_ice_sha256":hashlib.sha256(blob).hexdigest(),
            "ice_version":header["codec_version"],
            "frame_count":header["frame_count"],
            "sample_rate_hz":header["sample_rate_hz"],
            "rawchannel_sets":sets,
            "rawchannel_group_offsets":pointers,
            "channel_to_ymt_bone_mapping":"unverified",
            "decoded_keyframe_trs_count":0,
            "playable_ycd":False})
        print("VERIFIED",owner,name,"frames",header["frame_count"],
              "codec",header["codec_version"],"channel_sets",sets,flush=True)
    return observations

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--output",type=Path,
        default=ROOT/"out/tlou2_native/codec_structure.json")
    opts=parser.parse_args()
    report={"schema":"northstar.ice.channel_structure.v1",
            "note":"Not an ICE decoder; original keyframes are not yet reconstructed",
            "clips":[]}
    for owner,bank,pak,names in BANKS:
        report["clips"].extend(inspect(owner,bank,pak,names))
    opts.output.parent.mkdir(parents=True,exist_ok=True)
    opts.output.write_text(json.dumps(report,indent=2)+"\n",encoding="utf8")
    print("REPORT",opts.output,"TRS decoded",0)
if __name__=="__main__":main()
