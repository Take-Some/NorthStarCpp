#!/usr/bin/env python3
"""Verify existing Abby YCD dictionary identity/timing against the installed ICE PAK.

Name, resource offset, frame count and sample rate parity do NOT establish
original bone-key parity: no decompressed ICE skeleton poses are asserted.
"""
from __future__ import annotations
import hashlib,json,struct,zlib,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from collections import Counter
from tools.native_pak import NaughtyDogPak
from tools.native_ice_header import parse_header
ROOT=Path(__file__).resolve().parents[2]
SOURCE=ROOT/"out/tlou2_native/abby_original/paks/anim-abby-player-mm-explore.pak"
YCD=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations/mm-explore.ycd"
OUT=ROOT/"out/tlou2_native/abby_original/mm_explore_source_parity.json"
PRIVATE=ROOT/"out/tlou2_native/abby_original/mm_explore_runtime_provenance.json"

def run():
    pak=NaughtyDogPak(SOURCE)
    originals={record["name"]:record for record in pak.typed("ANIM")}
    binary=YCD.read_bytes()
    if binary[:4]!=b"NEF8":raise ValueError("Invalid YCD")
    packed,plain=struct.unpack_from("<QQ",binary,16)
    data=zlib.decompress(binary[-packed:],-15)
    if len(data)!=plain:raise ValueError("YCD body corrupt")
    metadata=json.loads(binary[32:-packed])
    provenance=json.loads(PRIVATE.read_text("utf8")) if PRIVATE.exists() else {}
    reference_by_name={entry["name"]:entry.get("source_clip","")
        for entry in provenance.get("clips",[])}
    version,count,table,strings,_,_=struct.unpack_from("<IIQQQQ",data,0)
    if version!=3 or count>2000 or count!=len(metadata["entries"]):
        raise ValueError("Unexpected Abby clip dictionary")
    reasons=Counter()
    rows=[]
    for i in range(count):
        rec=table+i*64
        offset=struct.unpack_from("<I",data,rec+8)[0]
        start=strings+offset
        name=data[start:data.index(b"\0",start)].decode("utf8")
        ntracks,frames=struct.unpack_from("<II",data,rec+16)
        rate=struct.unpack_from("<f",data,rec+28)[0]
        info=originals.get(name)
        result={"name":name,"ycd_frames":frames,"ycd_tracks":ntracks,
                "ycd_fps":rate,"name_match":bool(info),
                "frame_match":False,"rate_match":False,
                "source_offset_match":False,"verified_bone_keys":False}
        if info:
            addr=pak.pointer(info["offset"]+56)
            length=pak.u32(addr+8)
            raw=pak.data[addr:addr+length]
            ice=parse_header(raw)
            result["frame_match"]=frames==ice["frame_count"]
            result["rate_match"]=abs(rate-ice["sample_rate_hz"])<.01
            result["ice_sha256"]=hashlib.sha256(raw).hexdigest()
            matching=[x for x in metadata["entries"] if x["name"]==name]
            text=matching[0]["metadata"].get("source_clip","") if matching else ""
            if not text:text=reference_by_name.get(name,"")
            result["source_offset_match"]=(
                f"resource_offset=0x{info['offset']:08x}" in text.lower())
        for key in ("name_match","frame_match","rate_match","source_offset_match"):
            if result[key]:reasons[key]+=1
        rows.append(result)
    report={"schema":"northstar.endorphin.abby_existing_ycd_ice_parity.v1",
            "source_pak_sha256":hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
            "existing_ycd_sha256":hashlib.sha256(binary).hexdigest(),
            "clips":count,"parity":dict(reasons),
            "full_ice_pose_decoded":False,"verified_original_bone_keys":0,
            "status":"IDENTITY_ONLY","items":rows}
    OUT.parent.mkdir(parents=True,exist_ok=True)
    OUT.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print("IDENTITY PARITY",count,dict(reasons),
          "pose_key_source_parity=UNVERIFIED")
    return report

if __name__=="__main__":run()
