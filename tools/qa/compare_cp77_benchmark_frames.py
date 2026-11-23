#!/usr/bin/env python3
"""Compare source-game and NorthStar benchmark PNGs at the SAME timeline offsets.

No image is synthesised or substituted. Reports FAIL until original captured
frames, NorthStar captures, source marker registration, and capture evidence
are all present. Uses only Python standard library (8-bit PNG).
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROJECT = ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT = ROOT/"out/qa/cp77_opt_round7"
PLAN = OUT/"reference_frame_comparison.json"
EVIDENCE = OUT/"frame_pairs/capture_evidence.json"
CAMERA = PROJECT/"official_benchmark_camera_manifest.json"
MAGIC = b"\x89PNG\r\n\x1a\n"

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def decode_png(path):
    data = path.read_bytes()
    if not data.startswith(MAGIC):
        raise ValueError(f"Not a PNG: {path}")
    off=8; compressed=[]; palette=None; trans=b""
    width=height=ctype=depth=interlace=None
    while off+12<=len(data):
        length=struct.unpack_from(">I",data,off)[0]
        typ=data[off+4:off+8]
        end=off+12+length
        if end>len(data):raise ValueError("Truncated PNG chunk")
        payload=data[off+8:off+8+length]
        crc=struct.unpack_from(">I",data,off+8+length)[0]
        if zlib.crc32(typ+payload)&0xffffffff != crc:
            raise ValueError(f"PNG CRC mismatch: {typ!r}")
        if typ==b"IHDR":
            width,height,depth,ctype,comp,flt,interlace=struct.unpack(">IIBBBBB",payload)
        elif typ==b"PLTE":palette=payload
        elif typ==b"tRNS":trans=payload
        elif typ==b"IDAT":compressed.append(payload)
        elif typ==b"IEND":break
        off=end
    if not width or not height or depth!=8 or interlace!=0 or ctype not in (0,2,3,4,6):
        raise ValueError("Requires 8-bit non-interlaced grayscale/RGB/RGBA/palette PNG")
    channels={0:1,2:3,3:1,4:2,6:4}[ctype]
    scan=width*channels
    raw=zlib.decompress(b"".join(compressed))
    if len(raw)!=(scan+1)*height:
        raise ValueError("Incorrect PNG payload length")
    rgb=bytearray(width*height*3)
    prev=bytearray(scan)
    offset=0
    for y in range(height):
        filt=raw[offset];offset+=1
        row=bytearray(raw[offset:offset+scan]);offset+=scan
        if filt not in (0,1,2,3,4):raise ValueError("Unsupported PNG filter")
        for i in range(scan):
            a=row[i-channels] if i>=channels else 0
            b=prev[i]
            c=prev[i-channels] if i>=channels else 0
            if filt==1:v=a
            elif filt==2:v=b
            elif filt==3:v=(a+b)//2
            elif filt==4:
                p=a+b-c;da=abs(p-a);db=abs(p-b);dc=abs(p-c)
                v=a if da<=db and da<=dc else b if db<=dc else c
            else:v=0
            row[i]=(row[i]+v)&255
        for x in range(width):
            j=x*channels;k=(y*width+x)*3
            if ctype==2 or ctype==6:rgb[k:k+3]=row[j:j+3]
            elif ctype==3:
                ix=row[j]*3
                if palette is None or ix+3>len(palette):
                    raise ValueError("PNG palette index out of bounds")
                rgb[k:k+3]=palette[ix:ix+3]
            else:rgb[k:k+3]=bytes((row[j],))*3
        prev=row
    return width,height,rgb

def metrics(original, northstar, stride=4, edge_threshold=40):
    w,h,left=original
    ww,hh,right=northstar
    if (w,h)!=(ww,hh):raise ValueError(f"Resolution mismatch {(w,h)} vs {(ww,hh)}")
    # Subsampled metric. Identical deterministic coordinates for both captures.
    xs=list(range(0,w,stride));ys=list(range(0,h,stride))
    colors=[];whites=extras=0;err=0.;edge_inter=edge_union=0
    prev_left=None;prev_right=None
    for y in ys:
        row_left=[];row_right=[]
        for k,x in enumerate(xs):
            index=(y*w+x)*3
            l=left[index:index+3];r=right[index:index+3]
            err+=sum(abs(l[i]-r[i]) for i in range(3))
            bright_l=min(l)>=245;bright_r=min(r)>=245
            whites+=int(bright_l)
            extras+=int(bright_r and not bright_l)
            lum_l=(77*l[0]+150*l[1]+29*l[2])//256
            lum_r=(77*r[0]+150*r[1]+29*r[2])//256
            row_left.append(lum_l);row_right.append(lum_r)
            if k>0 and prev_left is not None:
                edge_a=(abs(lum_l-row_left[k-1])>=edge_threshold or
                        abs(lum_l-prev_left[k])>=edge_threshold)
                edge_b=(abs(lum_r-row_right[k-1])>=edge_threshold or
                        abs(lum_r-prev_right[k])>=edge_threshold)
                edge_inter+=int(edge_a and edge_b)
                edge_union+=int(edge_a or edge_b)
        prev_left,prev_right=row_left,row_right
    count=len(xs)*len(ys)
    return {"width":w,"height":h,"sample_stride_px":stride,
            "sampled_pixels":count,"mae":round(err/(count*3*255),6),
            "edge_iou":round(edge_inter/edge_union if edge_union else 1.,6),
            "extra_white_fraction":round(extras/count,6),
            "source_white_fraction":round(whites/count,6)}

def compare(plan=PLAN,evidence_file=EVIDENCE):
    doc=json.loads(plan.read_text(encoding="utf8"))
    cam=json.loads(CAMERA.read_text(encoding="utf8"))
    evidence=json.loads(evidence_file.read_text(encoding="utf8")) if evidence_file.is_file() else {}
    threshold=doc["metric_thresholds"]
    reasons=[];results=[]
    if not cam.get("source_marker_world_transform_verified"):
        reasons.append("SOURCE_MARKER_UNVERIFIED")
    if not cam.get("source_marker_world_rotation_verified"):
        reasons.append("SOURCE_MARKER_ROTATION_UNVERIFIED")
    if not evidence:
        reasons.append("CAPTURE_EVIDENCE_MISSING")
    if evidence.get("source_scene_sha256")!=cam.get("source_scene_sha256"):
        reasons.append("SOURCE_SCENE_PROVENANCE_MISMATCH")
    if not evidence.get("original_game_version") or not evidence.get("northstar_build"):
        reasons.append("CAPTURE_BUILD_PROVENANCE_MISSING")
    captured=evidence.get("pairs",[])
    by_time={(c.get("original_time_s"),c.get("northstar_time_s")):c for c in captured}
    for row in doc["pairs"]:
        t=float(row["original_time_s"]);n=float(row["northstar_time_s"])
        result={"original_time_s":t,"northstar_time_s":n}
        errors=[]
        if abs(n-t-5.)>.0005:errors.append("TIMESTAMP_ALIGNMENT_ERROR")
        evidence_row=by_time.get((t,n),{})
        for role in ("original","northstar"):
            path=Path(row[role])
            if not path.is_file():
                errors.append(f"{role.upper()}_FRAME_NOT_CAPTURED")
            elif digest(path)!=evidence_row.get(role+"_sha256"):
                errors.append(f"{role.upper()}_CAPTURE_HASH_UNVERIFIED")
        if not errors:
            try:
                m=metrics(decode_png(Path(row["original"])),
                          decode_png(Path(row["northstar"])))
                result.update(m)
                if m["mae"]>threshold["max_mae"]:errors.append("COLOR_MAE")
                if m["edge_iou"]<threshold["min_edge_iou"]:errors.append("GEOMETRY_EDGE_IOU")
                if m["extra_white_fraction"]>threshold["max_extra_white"]:
                    errors.append("MISSING_OR_FALLBACK_MATERIALS")
            except (ValueError,struct.error,zlib.error) as exc:
                errors.append("INVALID_CAPTURE: "+str(exc))
        result["status"]="PASS" if not errors else "FAIL"
        result["errors"]=errors
        results.append(result)
    status="PASS" if not reasons and results and all(x["status"]=="PASS" for x in results) else "FAIL"
    return {"schema":"northstar.cp77.original-frame-comparison.v2","status":status,
            "source_scene_sha256":cam.get("source_scene_sha256"),
            "camera_marker_world_transform_verified":bool(cam.get("source_marker_world_transform_verified")),
            "capture_evidence_sha256":digest(evidence_file) if evidence else None,
            "pairs_evaluated":len(results),
            "pairs_passed":sum(x["status"]=="PASS" for x in results),
            "blocking_reasons":reasons,"pair_results":results,
            "metrics_are_subsampled":True,
            "note":"Matched real captured frames; no synthetic reference images. PASS needs complete provenance and every pair."}

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--plan",type=Path,default=PLAN)
    ap.add_argument("--evidence",type=Path,default=EVIDENCE)
    ap.add_argument("--output",type=Path,default=OUT/"reference_frame_comparison_evaluated.json")
    args=ap.parse_args()
    report=compare(args.plan,args.evidence)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps(report,ensure_ascii=False,indent=2))
    return 0 if report["status"]=="PASS" else 2

if __name__=="__main__":
    raise SystemExit(main())
