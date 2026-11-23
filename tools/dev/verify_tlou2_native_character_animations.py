#!/usr/bin/env python3
"""Validate preserved original TLOU2R ICE clips against their original PAKs.

This is source provenance QA, not ICE decoding, retargeting or YCD playback.
"""
from __future__ import annotations
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct
import sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from native_pak import NaughtyDogPak
from tools.dev.retarget_nightcity_npc_ycd import skeleton

def verify(folder:Path):
    manifest=json.loads((folder/"manifest.json").read_text("utf8"))
    entries=manifest["clips"]
    seen=set()
    grouped={}
    for item in entries:
        key=(item["source_pack_name"],item["name"])
        if key in seen:raise ValueError("Duplicate source clip "+str(key))
        seen.add(key)
        grouped.setdefault(item["source_pack_name"],[]).append(item)
    count=0
    by_kind=Counter()
    for name,items in grouped.items():
        pak=NaughtyDogPak(Path(items[0]["source_pak"]))
        sources={x["name"]:x for x in pak.typed("ANIM")}
        for item in items:
            record=sources.get(item["name"])
            if record is None:raise ValueError("Missing native ANIM "+item["name"])
            ice_at=pak.pointer(record["offset"]+56)
            raw_at=pak.pointer(record["offset"]+64)
            if ice_at!=item["source_data_offset"] or raw_at!=item["source_rawchannels_offset"]:
                raise ValueError("Changed native ANIM pointers "+item["name"])
            path=folder/item["filename"]
            if not path.resolve().is_relative_to(folder.resolve()):
                raise ValueError("Unsafe output path "+str(path))
            payload=path.read_bytes()
            size=item["bytes"]
            if len(payload)!=size or hashlib.sha256(payload).hexdigest()!=item["sha256"]:
                raise ValueError("ICE output integrity mismatch "+item["name"])
            if pak.data[ice_at:ice_at+size]!=payload:
                raise ValueError("ICE no longer matches original PAK "+item["name"])
            if payload[:4]!=bytes.fromhex("02014341") or size<128:
                raise ValueError("Unexpected ICE format "+item["name"])
            internal=struct.unpack_from("<I",payload,8)[0]
            if internal!=size:
                raise ValueError("ICE declared length mismatch "+item["name"])
            kind=struct.unpack_from("<H",payload,12)[0]
            by_kind[str(kind)]+=1
            count+=1
    if count!=manifest["summary"]["native_ice_buffers"]:
        raise ValueError("ICE manifest count mismatch")
    print("VERIFIED",folder,"ICE",count,"kinds",dict(by_kind),
          "stream/unresolved",len(manifest["unresolved"]),flush=True)
    return count

def main():
    roots=[
        ROOT/"out/tlou2_native/ice_animations",
        ROOT/"out/tlou2_native/ice_isaac"
    ]
    counts=[verify(folder) for folder in roots]
    for slug in ("ellie","isaac"):
        rig=skeleton(slug)
        names={entry[0] for entry in rig}
        required={"root","pelvis","l_shoulder","r_shoulder","l_elbow",
                  "r_elbow","l_wrist","r_wrist","l_knee","r_knee"}
        if not required.issubset(names):
            raise ValueError(f"{slug} YMT missing body joints {required-names}")
        print("SKELETON",slug,"joints",len(rig),
              "required_body_joints",len(required),"status=structurally_valid",
              "ICE_to_YMT_mapping=unverified")
    streams=ROOT/"out/tlou2_native/extracted/world-forward-base/streams"
    data=json.loads((streams/"manifest.json").read_text("utf8"))
    for item in data["streams"]:
        blob=Path(item["file"]).read_bytes()
        if len(blob)!=item["bytes"] or hashlib.sha256(blob).hexdigest()!=item["sha256"]:
            raise ValueError("STM stream hash mismatch "+item["entry"])
    print("VERIFIED",len(data["streams"]),"original STM companions")
    print("PASS total native ICE buffers",sum(counts),
          "no claim of decoded joint animation or playable YCD")
if __name__=="__main__":
    main()
