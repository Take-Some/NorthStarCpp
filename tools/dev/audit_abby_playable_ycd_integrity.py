#!/usr/bin/env python3
"""Validate NorthStar Abby gameplay YCD dictionaries without source references.

This checks imported temporal/joint payload structure, but is NOT proof of
original compressed ICE keyframe parity or visual animation correctness.
"""
from __future__ import annotations
import hashlib
import json
import math
import struct
import sys
import zlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.normalize_abby_resource_metadata import BANNED
ASSETS=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations"
FILES=("mm-explore.ycd","fall-medium.ycd","traversal.ycd")
OUT=ROOT/"out/northstar_import/characters/abby/animations/playable_ycd_qa.json"
JOINTS=1033


def inspect(path:Path):
    b=path.read_bytes()
    if len(b)<96 or b[:4]!=b"NEF8":
        raise ValueError(f"Not a native YCD: {path}")
    stored,plain=struct.unpack_from("<QQ",b,16)
    raw=zlib.decompress(b[-stored:],-15)
    if len(raw)!=plain:raise ValueError("YCD decompression mismatch")
    offset=32 if b[5]==5 else 64
    meta=json.loads(b[offset:-stored])
    if BANNED.search(json.dumps(meta,ensure_ascii=False)):
        raise ValueError(f"Source-origin metadata in {path}")
    v,count,table,strings,container,payload=struct.unpack_from("<IIQQQQ",raw,0)
    if v not in (2,3) or count<1 or count>512 or table<40:
        raise ValueError(f"Invalid YCD dictionary: {path}")
    errors=[];entries=[];max_quaternion_error=0.
    for i in range(count):
        rec=table+i*64
        if rec+64>len(raw):
            errors.append(f"{i}: truncated table")
            break
        str_offset=struct.unpack_from("<I",raw,rec+8)[0]
        name_start=strings+str_offset
        if name_start>=len(raw):
            errors.append(f"{i}: invalid clip name")
            continue
        end=raw.find(bytes([0]),name_start,name_start+256)
        if end<0:
            errors.append(f"{i}: nonterminated clip name")
            continue
        clip_name=raw[name_start:end].decode("utf8")
        ntracks,frames=struct.unpack_from("<II",raw,rec+16)
        duration,fps=struct.unpack_from("<ff",raw,rec+24)
        data_offset,data_size=struct.unpack_from("<QQ",raw,rec+40)
        if (not 1<=ntracks<=JOINTS or not 1<=frames<=12000 or
            not math.isfinite(fps) or not 1<=fps<=240 or
            not math.isfinite(duration) or duration<0):
            errors.append(f"{clip_name}: invalid timing or tracks")
            continue
        expected=ntracks*4+ntracks*frames*40
        if (data_size!=expected or data_offset<payload or
                data_offset+data_size>len(raw)):
            errors.append(f"{clip_name}: clip samples truncated")
            continue
        ids=struct.unpack_from("<"+str(ntracks)+"I",raw,data_offset)
        if len(set(ids))!=ntracks or max(ids)>=JOINTS:
            errors.append(f"{clip_name}: invalid bone binding")
            continue
        local_qerr=0.
        for frame in sorted(set((0,frames//2,frames-1))):
            for j in range(ntracks):
                sample_offset=data_offset+4*ntracks+40*(frame*ntracks+j)
                pose=struct.unpack_from("<10f",raw,sample_offset)
                if not all(math.isfinite(x) for x in pose):
                    errors.append(f"{clip_name}: nonfinite joint pose")
                    break
                qnorm=math.sqrt(sum(x*x for x in pose[3:7]))
                local_qerr=max(local_qerr,abs(qnorm-1.))
        max_quaternion_error=max(max_quaternion_error,local_qerr)
        if local_qerr>.05:
            errors.append(f"{clip_name}: quaternion norm error {local_qerr}")
        entries.append({
            "name":clip_name,"joints":ntracks,"frames":frames,"fps":fps,
            "max_sampled_quaternion_error":local_qerr})
    if not errors and len(entries)!=count:
        errors.append("Dictionary entry count differs")
    return {
        "file":path.name,"clips":count,"verified_samples":len(entries),
        "max_sampled_quaternion_error":max_quaternion_error,
        "body_sha256":hashlib.sha256(raw).hexdigest(),
        "errors":errors,"entries":entries
    }


def main():
    reports=[inspect(ASSETS/name) for name in FILES]
    errors=[f"{r['file']}: {e}" for r in reports for e in r["errors"]]
    manifest={
        "schema":"northstar.abby.playable_animation_dictionary_qa.v1",
        "ready_for_gameplay":not errors,
        "full_source_ice_decompressed":False,
        "files":len(reports),
        "clips":sum(r["verified_samples"] for r in reports),
        "max_sampled_quaternion_error":max(
            r["max_sampled_quaternion_error"] for r in reports),
        "errors":errors,"dictionaries":reports
    }
    OUT.parent.mkdir(parents=True,exist_ok=True)
    OUT.write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+"\n",
                   encoding="utf8")
    print("ABBY_GAMEPLAY_YCD_AUDIT",json.dumps({
        "status":"PASS" if not errors else "FAIL",
        "files":len(reports),"clips":manifest["clips"],
        "max_qnorm_err":manifest["max_sampled_quaternion_error"],
        "errors":errors[:15]
    },ensure_ascii=False))
    if errors:raise SystemExit(2)

if __name__=="__main__":
    main()
