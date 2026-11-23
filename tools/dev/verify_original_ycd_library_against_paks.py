#!/usr/bin/env python3
"""End-to-end, independent source PAK -> NorthStar YCD v4 fidelity audit.

For EVERY original source-channel YCD, re-read the actual ANIM from its PAK;
extract original per-frame Q/T/S; verify channel hashes/encoding/source hashes,
every converted frame, and reconstructed original byte stream.

This proves only ORIGINAL AUXILIARY RAWCHANNELS parity, NEVER full ICE body
playability. A missing source file or unmatched clip is fatal. No writes to
sharedAssets and no blind character/actor assignment.
"""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.native_rawchannels_to_ycd import OUT, unpack
from tools.dev.audit_native_ice_rawchannel_coverage import BASE, ARCHIVES
from tools.dev.verify_native_rawchannel_roundtrip import reconstruct

ROOT=Path(__file__).resolve().parents[2]

def verify(library:Path,limit:int=0)->dict:
    root=library.resolve()
    manifest=json.loads((root/"manifest.json").read_text(encoding="utf8"))
    if (manifest.get("schema")!="northstar.tlou2.source_channel_library.v1"
        or manifest.get("playable") is not False
        or manifest.get("full_ice_decoded") is not False):
        raise ValueError("Expected nonplayable original source-channel library")
    indexed={}
    for entry in manifest["files"]:
        rel=Path(entry["file"])
        if rel.is_absolute() or ".." in rel.parts:
            raise ValueError("Unsafe staged file path")
        stem=rel.parts[0]
        if stem not in indexed:indexed[stem]=[]
        indexed[stem].append(entry)
    known={bank.lower().replace("/","_").replace(".pak",""):bank for bank in ARCHIVES}
    unknown=set(indexed)-set(known)
    if unknown:raise ValueError("Unrecognized original PAK groups: "+str(unknown))
    counters=Counter()
    errors=[]
    for stem,bank in known.items():
        by_stem=indexed.get(stem,[])
        if not by_stem:continue
        pak=NaughtyDogPak(BASE/bank)
        originals={item["name"]:item for item in pak.typed("ANIM")}
        for entry in by_stem:
            if limit and counters["verified_ycd"]>=limit:break
            title=entry["original_clip"]
            if title not in originals:
                errors.append({"file":entry["file"],"error":"missing original ANIM"})
                continue
            try:
                source=read_native_rawchannels(pak,title)
                file=(root/entry["file"]).resolve()
                if not file.is_relative_to(root) or not file.is_file():
                    raise ValueError("Missing source-derived YCD")
                binary=file.read_bytes()
                if hashlib.sha256(binary).hexdigest()!=entry["output_ycd_sha256"]:
                    raise ValueError("YCD file hash differs from manifest")
                meta,ids,tracks,frames=unpack(binary)
                original_tracks=[c for c in source["channels"] if c["samples"] is not None]
                if (meta["source_ice_sha256"]!=source["original_ice_sha256"]
                    or meta["source_pak_sha256"]!=source["original_pak_sha256"]
                    or meta["original_clip"]!=title
                    or frames!=source["frame_count"]
                    or ids!=[int(c["channel_hash"],16) for c in original_tracks]
                    or tracks!=[c["samples"] for c in original_tracks]
                    or meta["source_encoding"]!=[c["encoding"] for c in original_tracks]
                    or meta["missing_source_hashes"]!=[
                        c["channel_hash"] for c in source["channels"]
                        if c["samples"] is None
                    ] or meta.get("playable") is not False):
                    raise ValueError("Mismatch in authenticated original channel metadata/keys")
                for channel in original_tracks:
                    raw=reconstruct(channel)
                    begin=channel["source_data_offset"]
                    if (raw!=pak.data[begin:begin+len(raw)]
                        or hashlib.sha256(raw).hexdigest()!=channel["raw_sample_sha256"]):
                        raise ValueError("Source TRS raw-byte mismatch")
                    counters["source_bytes_verified"]+=len(raw)
                    counters["trs_channels_verified"]+=1
                    counters["trs_samples_verified"]+=channel["sample_count"]
                counters["verified_ycd"]+=1
            except (ValueError,OSError,KeyError,IndexError,TypeError) as exc:
                errors.append({"file":entry["file"],"error":str(exc)})
    if not limit:
        if counters["verified_ycd"]!=manifest["summary"]["files"]:
            errors.append({"error":"Staged file count mismatch"})
        if counters["trs_channels_verified"]!=manifest["summary"]["channels"]:
            errors.append({"error":"Staged channel count mismatch"})
        if counters["trs_samples_verified"]!=manifest["summary"]["keyframes"]:
            errors.append({"error":"Staged frame count mismatch"})
    return {
        "schema":"northstar.tlou2.original_ycd_v4_source_parity.v1",
        "source":str(root),
        "status":"PASS" if not errors and counters["verified_ycd"] else "FAIL",
        "counts":dict(counters),
        "failures":errors[:60],
        "scope":"Original ANIM_RAWCHANNELS only, NOT full ICE skeleton tracks",
        "playable_ycd_v3_verified":0,
        "full_skeletal_parity_verified":False,
    }

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--library",type=Path,default=OUT/"library")
    p.add_argument("--limit",type=int,default=0)
    p.add_argument("--output",type=Path,default=ROOT/"out/tlou2_native/source_library_parity.json")
    args=p.parse_args()
    report=verify(args.library,args.limit)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(report["status"],report["counts"])
    for failure in report["failures"][:8]:print("FAIL",failure)
    if report["status"]!="PASS":raise SystemExit(2)

if __name__=="__main__":main()
