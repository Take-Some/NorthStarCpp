#!/usr/bin/env python3
"""Byte-for-byte source parity for all decoded original RAWCHANNELS samples.

Re-encodes each decoded Q/T/S track into the exact original f16/f32 byte
layout, checks it against the PAK source and reports zero-error comparison.
This verifies supported RAWCHANNELS only. It cannot validate incomplete ICE
bone tracks or certify that a playable YCD matches the game's full animation.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
from collections import Counter

from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.dev.audit_native_ice_rawchannel_coverage import ARCHIVES,BASE,ROOT

def reconstruct(c:dict)->bytes:
    samples=c["samples"]
    if not samples:raise ValueError("No recovered original source frames")
    t=c["source_float_precision"]
    fmt="e" if t=="IEEE754 binary16" else "f" if t=="IEEE754 binary32" else None
    if not fmt:raise ValueError("Unknown source format")
    flags=c["animated_components"]
    blob=bytearray()
    for i,values in enumerate(samples):
        if len(values)!=10:raise ValueError("Invalid TRS")
        q=values[3:7]
        p=values[0:3]
        sc=values[7:10]
        if i==0:
            blob.extend(struct.pack("<10"+fmt,*q,*p,*sc))
        else:
            seq=(q if flags["quaternion"] else [])+(
                p if flags["translation"] else [])
            if seq:blob.extend(struct.pack("<"+str(len(seq))+fmt,*seq))
    return bytes(blob)

def run(limit=0):
    stats=Counter()
    formats=Counter()
    failures=[]
    archives=[]
    for bank in ARCHIVES:
        path=BASE/bank
        if not path.is_file():
            failures.append({"archive":bank,"reason":"missing"})
            continue
        pak=NaughtyDogPak(path)
        entries=pak.typed("ANIM")
        archives.append(bank)
        for record in entries:
            if limit and stats["clips"]>=limit:break
            try:
                doc=read_native_rawchannels(pak,record["name"])
            except ValueError:
                stats["unavailable_ice"]+=1
                continue
            stats["clips"]+=1
            for c in doc["channels"]:
                if c["samples"] is None:continue
                raw=reconstruct(c)
                start=c["source_data_offset"]
                original=pak.data[start:start+len(raw)]
                same=raw==original
                goodhash=hashlib.sha256(raw).hexdigest()==c["raw_sample_sha256"]
                if not same or not goodhash or len(raw)!=c["original_qt_scale_bytes"]:
                    failures.append({"archive":bank,"clip":record["name"],
                                     "format":c["encoding"],
                                     "hash":c["channel_hash"],
                                     "parity":same,
                                     "sha256":goodhash})
                stats["decoded_channels"]+=1
                stats["verified_trs_frames"]+=len(c["samples"])
                stats["compared_source_bytes"]+=len(raw)
                formats[c["encoding"]]+=1
    return {
        "schema":"northstar.tlou2.rawchannel_source_roundtrip.v1",
        "archives":archives,
        "status":"PASS" if not failures and stats["decoded_channels"] else "FAIL",
        "counts":dict(stats),
        "formats":dict(formats),
        "failed_samples":failures[:40],
        "full_ice_decoded":False,
        "native_YCD_installed":False,
        "note":"Byte-exact across decoded RAWCHANNELS; not independent full-body ICE proof",
    }

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--limit",type=int,default=0)
    ap.add_argument("--output",type=Path,
        default=ROOT/"out/tlou2_native/rawchannel_roundtrip.json")
    opts=ap.parse_args()
    report=run(opts.limit)
    opts.output.parent.mkdir(parents=True,exist_ok=True)
    opts.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",
                           encoding="utf8")
    print("PARITY",report["status"],"COUNTS",report["counts"],
          "FORMATS",report["formats"],flush=True)
    if report["failed_samples"]:
        print("FAIL",report["failed_samples"][:4],file=sys.stderr)
        raise SystemExit(2)

if __name__=="__main__":main()
