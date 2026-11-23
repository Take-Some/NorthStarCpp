#!/usr/bin/env python3
"""Source-to-YCD provenance and structural parity audit.

Does not decode ICE. Never treats a matching clip name or simple 30 Hz YCD
as proof of matching motion. For source-exact acceptance, a decoder must have
reconstructed original bone keys and independent per-frame comparisons.
"""
from __future__ import annotations
import argparse,hashlib,json,struct,zlib
from pathlib import Path
from blake3 import blake3
from tools.dev.prepare_original_animation_import import prepare,SHARED,STAGING
from tools.native_rawchannels_to_ycd import OUT as YCD_SOURCE_OUT,unpack as unpack_source_ycd

def inspect_ycd(path:Path):
    blob=path.read_bytes()
    if len(blob)<64 or blob[:4]!=b"NEF8" or blob[4]!=2:
        raise ValueError("Not NorthStar NEF8 YCD")
    packed,plain=struct.unpack_from("<QQ",blob,16)
    if not (0<packed<=len(blob)-64 and 0<plain<=64_000_000):
        raise ValueError("Invalid packed length")
    data=zlib.decompress(blob[-packed:],-15)
    if len(data)!=plain or blake3(data).digest()!=blob[32:64]:
        raise ValueError("YCD checksum mismatch")
    meta=json.loads(blob[64:-packed].decode("utf8"))
    ver,count,offset,strings,_,payload=struct.unpack_from("<IIQQQQ",data,0)
    if (ver,count,offset)!=(3,1,48):
        raise ValueError("Invalid native animation dictionary header")
    tracks,frames=struct.unpack_from("<II",data,offset+16)
    duration,fps=struct.unpack_from("<ff",data,offset+24)
    start,length=struct.unpack_from("<QQ",data,offset+40)
    if not (0<tracks<=4096 and 0<frames<=12000 and
            length==tracks*(4+40*frames) and start+length<=len(data)):
        raise ValueError("Malformed native track data")
    return {"meta":meta,"frames":frames,"fps":fps,"tracks":tracks,
            "sha256":hashlib.sha256(blob).hexdigest(),"duration":duration}

def audit():
    queue=prepare()
    results=[]
    for actor in ("ellie","isaac"):
        for role in ("idle","walk","run","sprint"):
            file=SHARED/"characters"/actor/"animations"/(role+".ycd")
            row={"actor":actor,"role":role,"ycd_path":str(file),
                 "source_exact":False,"original_pose_parity_verified":False}
            if not file.exists():
                row["status"]="missing_ycd"
                results.append(row)
                continue
            try:
                clip=inspect_ycd(file)
            except (ValueError,LookupError,struct.error,zlib.error) as exc:
                row["status"]="invalid_ycd"
                row["detail"]=str(exc)
                results.append(row)
                continue
            meta=clip.pop("meta")
            row.update(clip)
            row["source_format"]=meta.get("source_format")
            row["decoder"]=meta.get("decoder")
            row["source_sha256_in_ycd"]=meta.get("source_ice_sha256")
            if actor=="isaac":
                row["status"]="isaac_original_actor_source_unverified"
                results.append(row)
                continue
            original=queue["ellie_requested_originals"][role]
            row["original_source_name"]=original["clip"]
            row["original_source_sha256"]=original["source_sha256"]
            row["original_frames"]=original["frames"]
            row["original_fps"]=original["fps"]
            row["frame_count_match"]=clip["frames"]==original["frames"]
            row["sample_rate_match"]=abs(clip["fps"]-original["fps"])<1e-4
            row["original_source_hash_match"]=(
                meta.get("source_ice_sha256")==original["source_sha256"])
            row["decoder_identified"]=bool(meta.get("decoder"))
            if meta.get("source_format")!="ICE" or not (
                row["frame_count_match"] and row["sample_rate_match"] and
                row["original_source_hash_match"] and row["decoder_identified"]
            ):
                row["status"]="not_original_converted"
            else:
                # A provenance match is NOT a motion parity proof. A truly
                # independent decoded-frame compare is mandatory.
                row["status"]="needs_independent_frame_parity"
            results.append(row)
    staged=[]
    for path in sorted(YCD_SOURCE_OUT.rglob("*.ycd")) if YCD_SOURCE_OUT.exists() else []:
        meta,hashes,records,frames=unpack_source_ycd(path.read_bytes())
        if meta.get("playable") is not False or not hashes or len(records)!=len(hashes):
            raise ValueError("Staged original source YCD incorrectly claims gameplay readiness")
        staged.append({"path":str(path),"source_clip":meta["original_clip"],
                       "frames":frames,"source_raw_channels":len(hashes),
                       "original_source_hash":meta["source_ice_sha256"]})
    return {"schema":"northstar.animation.original_parity_audit.v1",
            "staged_source_ycd_v4_count":len(staged),
            "staged_source_ycd_v4":staged,
            "original_exact_verified":sum(r["source_exact"] for r in results),
            "original_pose_parity_verified":0,
            "tested_ycd":len(results),
            "status":"PASS" if all(r["source_exact"] for r in results) else
                     "NOT_SOURCE_EXACT",
            "results":results}

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--report",type=Path,
        default=STAGING/"original_ycd_parity_audit.json")
    ap.add_argument("--strict",action="store_true",
        help="Exit nonzero if any original animation parity is unverified")
    args=ap.parse_args()
    report=audit()
    args.report.parent.mkdir(parents=True,exist_ok=True)
    args.report.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",
                           encoding="utf8")
    for item in report["results"]:
        print(item["actor"],item["role"],item["status"],
              "YCD",item.get("frames","?"),
              "ORIGINAL",item.get("original_frames","unknown"))
    print("EXACT ORIGINAL YCD:",report["original_exact_verified"],
          "of",report["tested_ycd"])
    if args.strict and report["status"]!="PASS":
        raise SystemExit(2)

if __name__=="__main__":main()
