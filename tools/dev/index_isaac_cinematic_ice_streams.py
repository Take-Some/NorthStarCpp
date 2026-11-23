#!/usr/bin/env python3
"""Index independently validated original ICE buffers in Isaac-scene .stm.

Does not decode compressed skeletal transforms or claim that every block
belongs to Isaac: these are multi-actor cinematics (Abby, Manny, Isaac, etc).
The actor assignment requires ANIM_STREAM table resolution.

Only original source files are read. Index is saved outside sharedAssets.
"""
from __future__ import annotations
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct
from tools.native_ice_header import parse_header,IceFormatError

ROOT=Path(__file__).resolve().parents[2]
SOURCES=Path(r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\animations\isaac\cinematic_streams")
OUTPUT=ROOT/"out/tlou2_native/isaac_cinematic_stream_ice_index.json"
MARKER=b"\x02\x01CA"

def scan(folder:Path=SOURCES)->dict:
    if not folder.is_dir():raise FileNotFoundError(folder)
    reports=[]
    totals=Counter()
    for file in sorted(folder.rglob("*.stm")):
        data=file.read_bytes()
        hits=[]
        rejected=0
        nextpos=0
        while True:
            offset=data.find(MARKER,nextpos)
            if offset<0:break
            nextpos=offset+4
            if offset+64>len(data):rejected+=1;continue
            size=struct.unpack_from("<I",data,offset+8)[0]
            if not 64<=size<=20*1024*1024 or offset+size>len(data):
                rejected+=1;continue
            chunk=data[offset:offset+size]
            try:
                metadata=parse_header(chunk)
            except IceFormatError:
                rejected+=1;continue
            if metadata["kind"]!="compressed_ice_clip":
                rejected+=1;continue
            hits.append({
                "stream_offset":offset,
                "compressed_ice_bytes":size,
                "source_ice_sha256":hashlib.sha256(chunk).hexdigest(),
                "frame_count":metadata["frame_count"],
                "sample_rate_hz":metadata["sample_rate_hz"],
                "ice_codec_version":metadata["codec_version"],
                "scene_actor_binding":"not_yet_verified",
                "skeletal_frames_decoded":0
            })
            nextpos=offset+size
        frequencies=Counter(str(x["ice_codec_version"]) for x in hits)
        reports.append({
            "source_stm":str(file),
            "source_sha256":hashlib.sha256(data).hexdigest(),
            "bytes":len(data),
            "verified_ice_chunks":len(hits),
            "rejected_candidates":rejected,
            "codec_versions":dict(frequencies),
            "chunks":hits,
        })
        totals["source_streams"]+=1
        totals["verified_ice_chunks"]+=len(hits)
        totals["rejected_candidates"]+=rejected
        totals["compressed_ice_bytes"]+=sum(c["compressed_ice_bytes"] for c in hits)
        print(file.parent.name,"ICE",len(hits),"REJECTED",rejected,
              "CODECS",dict(frequencies),flush=True)
    report={
        "schema":"northstar.tlou2.isaac_scene_embedded_ice_index.v1",
        "data_ownership":"Original source cinematic PAK/STM, private",
        "clip_actor_binding_verified":False,
        "full_body_ice_decoded":False,
        "totals":dict(totals),"streams":reports,
    }
    return report
def main():
    result=scan()
    OUTPUT.parent.mkdir(parents=True,exist_ok=True)
    OUTPUT.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print("DONE",result["totals"],flush=True)
if __name__=="__main__":main()
