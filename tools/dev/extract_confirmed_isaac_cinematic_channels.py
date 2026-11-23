#!/usr/bin/env python3
"""Extract ONLY actor-qualified Isaac cinematic ANIMs from original sequence PAKs.

Source CIN_SEQUENCE has three ISAAC actor records per scene segment:
full/stream, first-frame chunk, last-frame chunk. The large full clip lives
in ANIM_STREAM/.stm and is NOT decoded. Store any provably decoded source
RAWCHANNELS as nonplayable YCD v4 under ignored out/, never runtime assets.
"""
from __future__ import annotations
import argparse
from pathlib import Path
import json,os
from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.native_rawchannels_to_ycd import build,unpack,ROOT

DEFAULT_SOURCE=Path(r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\archives\world-forward-base\actor97")
DEST=ROOT/"out/tlou2_native/staged_ycd/isaac_actor"

def extract(folder:Path=DEFAULT_SOURCE,out:Path=DEST):
    out=out.resolve()
    runtime=(ROOT/"engine/northstarcpp/resources/sharedAssets").resolve()
    if out.is_relative_to(runtime):raise ValueError("Unsafe source output under runtime")
    manifest=[]
    result_files=0
    for source in sorted(folder.glob("seq-fob-isaacs-refusal=*.pak")):
        pak=NaughtyDogPak(source)
        series=source.stem.rsplit("=",1)[-1]
        for anim in pak.typed("ANIM"):
            original=anim["name"]
            if not original.startswith("isaac="):continue
            row={"actor":"isaac","source_scene_pak":str(source),
                 "source_anim_reference":original,"segment":series,
                 "source_ownership_verified":True,
                 "playable":False,"complete_original_skeleton":False}
            try:
                doc=read_native_rawchannels(pak,original)
                row["ice_codec_version"]=doc["ice_codec_version"]
                row["original_ice_sha256"]=doc["original_ice_sha256"]
                row["frames"]=doc["frame_count"]
                row["decoded_source_tracks"]=doc["decoded_raw_channels"]
                row["total_source_tracks"]=doc["total_channels"]
                if doc["decoded_raw_channels"]>0:
                    dest=out/("isaac_refusal_"+series+"_"+(
                         "tail" if "chunk-last" in original else "body"))
                    blob,stats=build(doc,"isaac_actor",dest.name)
                    file=dest.with_suffix(".ycd")
                    file.parent.mkdir(parents=True,exist_ok=True)
                    if file.exists() and file.read_bytes()!=blob:
                        raise FileExistsError("Source YCD changed "+str(file))
                    if not file.exists():
                        tmp=file.with_suffix(".partial")
                        tmp.write_bytes(blob)
                        os.replace(tmp,file)
                    meta,hashes,tracks,frames=unpack(blob)
                    if tracks!=[c["samples"] for c in doc["channels"] if c["samples"] is not None]:
                        raise ValueError("YCD frame parity mismatch")
                    row["status"]="source_rawchannels_ycd_v4_staged"
                    row["output_ycd"]=str(file)
                    row["ycd_sha256"]=stats["ycd_sha256"]
                    result_files+=1
                else:
                    row["status"]="no_decoded_rawchannels"
            except (ValueError,KeyError,OSError) as exc:
                row["status"]="source_requires_cinematic_stream_decoder"
                row["reason"]=str(exc)[:300]
            manifest.append(row)
    data={"schema":"northstar.tlou2.isaac_actor_cinematic_source.v1",
          "identity":"source ANIM prefix isaac= only",
          "verified_original_actor_records":len(manifest),
          "staged_nonplayable_ycd":result_files,
          "full_original_skeleton_decoded":False,
          "staged_clips":manifest}
    out.mkdir(parents=True,exist_ok=True)
    (out/"manifest.json").write_text(
        json.dumps(data,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print("ACTOR_QUALIFIED",len(manifest),"SOURCE_YCD_V4",result_files)
    for m in manifest:print(m["segment"],m["source_anim_reference"],
                            m["status"],m.get("frames",""),m.get("decoded_source_tracks",""))
    return data

if __name__=="__main__":extract()
