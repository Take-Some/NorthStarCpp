#!/usr/bin/env python3
"""Source-exact Abby raw-channel staging, NOT full skeleton ICE decoding.

The original ANIM_RAWCHANNELS store a small number of independent channels,
not the complete rig. Never install these YCD v4 archives into sharedAssets.
Raw sample bitwise parity is verified against each original Naughty Dog PAK.
"""
from __future__ import annotations
import argparse, hashlib, json, os, sys
from collections import Counter
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.native_rawchannels_to_ycd import build,unpack
from tools.dev.verify_native_rawchannel_roundtrip import reconstruct

SOURCE=ROOT/"out/tlou2_native/abby_original/paks"
OUT=ROOT/"out/tlou2_native/abby_original/source_channels_ycd_v4"
RUNTIME=ROOT/"engine/northstarcpp/resources/sharedAssets"

def run(source:Path=SOURCE,out:Path=OUT,max_banks:int=0):
    out=out.resolve()
    if out.is_relative_to(RUNTIME.resolve()):
        raise ValueError("Nonplayable source channels cannot be installed into game assets")
    paks=sorted(source.glob("anim-abby-*.pak"))
    if max_banks:paks=paks[:max_banks]
    if not paks:raise FileNotFoundError("Abby source PAK banks not extracted")
    stats=Counter()
    failures=[]
    files=[]
    for bank in paks:
        pak=NaughtyDogPak(bank)
        name=bank.stem
        for i,entry in enumerate(pak.typed("ANIM")):
            stats["clips_found"]+=1
            try:
                original=read_native_rawchannels(
                    pak,entry["name"],entry_offset=entry["offset"])
                channels=[c for c in original["channels"] if c["samples"]]
                if not channels:
                    stats["no_raw_trs"]+=1
                    continue
                for c in channels:
                    raw=reconstruct(c)
                    begin=c["source_data_offset"]
                    if raw!=pak.data[begin:begin+len(raw)] or (
                        hashlib.sha256(raw).hexdigest()!=c["raw_sample_sha256"]):
                        raise ValueError("Original TRS bytes mismatch")
                    stats["raw_tracks_verified"]+=1
                    stats["raw_frames_verified"]+=len(c["samples"])
                outclip=f"clip_{i:05d}"
                data,meta=build(original,name,outclip)
                target=out/name/(outclip+".ycd")
                target.parent.mkdir(parents=True,exist_ok=True)
                if target.exists():
                    if target.read_bytes()!=data:
                        raise FileExistsError(f"Existing source changed: {target}")
                else:
                    pending=target.with_suffix(".partial")
                    pending.write_bytes(data)
                    os.replace(pending,target)
                decoded,hashes,records,n=unpack(data)
                if decoded.get("playable") is not False or n!=original["frame_count"]:
                    raise ValueError("Original rawchannel YCD validation failed")
                stats["source_ycd_files"]+=1
                files.append({
                    "file":target.relative_to(out).as_posix(),
                    "original_clip":entry["name"],"source_bank":bank.name,
                    "source_ice_sha256":original["original_ice_sha256"],
                    "source_pak_sha256":original["original_pak_sha256"],
                    "original_channels":original["total_channels"],
                    "verified_raw_channels":len(channels),
                    "frames":n,"bytes":len(data),"playable":False})
            except (ValueError,KeyError,IndexError,OverflowError) as exc:
                stats["failed"]+=1
                failures.append({"source_bank":bank.name,
                                 "clip":entry["name"],"reason":str(exc)[:260]})
        print("BANK",name,"SOURCE_YCD",stats["source_ycd_files"],
              "VERIFIED_RAW_FRAMES",stats["raw_frames_verified"],
              flush=True)
    report={
        "schema":"northstar.abby.original_rawchannels_source_archive.v1",
        "source":str(source),"runtime_install":False,
        "playable":False,"full_ice_decoded":False,
        "complete_skeletal_joint_binding":False,
        "counters":dict(stats),"errors":failures,"files":files}
    out.mkdir(parents=True,exist_ok=True)
    (out/"manifest.json").write_text(json.dumps(
        report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print("ABBY_SOURCE_RAWCHANNELS",
          json.dumps({"banks":len(paks),"clips":stats["clips_found"],
            "source_ycd":stats["source_ycd_files"],
            "verified_samples":stats["raw_frames_verified"],
            "failed":stats["failed"]}),flush=True)
    return report

if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("--source",type=Path,default=SOURCE)
    cli.add_argument("--out",type=Path,default=OUT)
    cli.add_argument("--max-banks",type=int,default=0)
    opts=cli.parse_args()
    run(opts.source,opts.out,opts.max_banks)
