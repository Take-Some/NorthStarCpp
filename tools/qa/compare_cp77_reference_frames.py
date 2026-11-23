#!/usr/bin/env python3
"""Compare actual PNG GPU captures of the original RED4 benchmark and NorthStar.

RED4 source t maps to NorthStar t+5s (native warmup). The source world marker
must be independently verified before a PASS is possible. No synthetic
reference screenshots or assumed camera transforms are accepted.
"""
from __future__ import annotations
import argparse,json,math,struct,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_opt_round7"
FRAMES=OUT/"frame_pairs"
TIMES=(0.0,10.0,25.0,35.2,50.0,69.0)
PNG_SIGNATURE=b"\x89PNG\r\n\x1a\n"

def png(path:Path):
    data=path.read_bytes()
    if not data.startswith(PNG_SIGNATURE):
        raise ValueError("Not a PNG: "+str(path))
    at=8;raw=bytearray();w=h=channels=None
    while at<len(data):
        n=struct.unpack_from(">I",data,at)[0];at+=4
        kind=data[at:at+4];at+=4
        payload=data[at:at+n];at+=n
        crc=struct.unpack_from(">I",data,at)[0];at+=4
        if zlib.crc32(kind+payload)&0xffffffff!=crc:
            raise ValueError("PNG CRC mismatch: "+str(path))
        if kind==b"IHDR":
            w,h,depth,color,comp,flt,interlace=struct.unpack(">IIBBBBB",payload)
            if depth!=8 or color not in (0,2,4,6) or interlace or comp or flt:
                raise ValueError("Unsupported PNG: use 8-bit noninterlaced RGB/RGBA")
            channels={0:1,2:3,4:2,6:4}[color]
        elif kind==b"IDAT":raw.extend(payload)
        elif kind==b"IEND":break
    if not w or not h:raise ValueError("PNG missing IHDR")
    decoded=zlib.decompress(raw)
    stride=w*channels
    if len(decoded)!=(stride+1)*h:raise ValueError("Unexpected PNG pixel payload")
    pixels=bytearray(w*h*3)
    prior=bytearray(stride);at=0
    for y in range(h):
        filter_type=decoded[at];at+=1
        row=bytearray(decoded[at:at+stride]);at+=stride
        if filter_type not in range(5):raise ValueError("Unknown PNG filter")
        for i in range(stride):
            a=row[i-channels] if i>=channels else 0
            b=prior[i]
            c=prior[i-channels] if i>=channels else 0
            if filter_type==1:row[i]=(row[i]+a)&255
            elif filter_type==2:row[i]=(row[i]+b)&255
            elif filter_type==3:row[i]=(row[i]+((a+b)//2))&255
            elif filter_type==4:
                p=a+b-c
                pa,pb,pc=abs(p-a),abs(p-b),abs(p-c)
                row[i]=(row[i]+(a if pa<=pb and pa<=pc else b if pb<=pc else c))&255
        for x in range(w):
            src=x*channels;dst=(y*w+x)*3
            if channels in (1,2):
                pixels[dst:dst+3]=bytes((row[src],)*3)
            else:
                pixels[dst:dst+3]=row[src:src+3]
        prior=row
    return w,h,pixels

def compare(ref,native,step=4):
    w,h,a=png(ref);w2,h2,b=png(native)
    if (w,h)!=(w2,h2):raise ValueError("Capture resolution mismatch")
    error=0;white_a=white_b=0;both_edges=any_edges=0;total=0
    def luma(buf,x,y):
        i=(y*w+x)*3
        return (54*buf[i]+183*buf[i+1]+19*buf[i+2])//256
    for y in range(0,h-step,step):
        for x in range(0,w-step,step):
            i=(y*w+x)*3
            for k in range(3):error+=abs(a[i+k]-b[i+k])
            white_a+=int(min(a[i:i+3])>=230)
            white_b+=int(min(b[i:i+3])>=230)
            ea=abs(luma(a,x,y)-luma(a,x+step,y))+abs(
                luma(a,x,y)-luma(a,x,y+step))>=45
            eb=abs(luma(b,x,y)-luma(b,x+step,y))+abs(
                luma(b,x,y)-luma(b,x,y+step))>=45
            both_edges+=int(ea and eb)
            any_edges+=int(ea or eb)
            total+=1
    return {"width":w,"height":h,"sampled_pixels":total,
            "mae":round(error/(total*3*255),6),
            "edge_iou":round(both_edges/any_edges,6) if any_edges else 1.0,
            "original_white_fraction":round(white_a/total,6),
            "northstar_white_fraction":round(white_b/total,6),
            "extra_white_fraction":round(max(0,white_b-white_a)/total,6)}

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--accept-reviewed",action="store_true")
    ap.add_argument("--reviewer-note",default="")
    args=ap.parse_args()
    camera=json.loads((PROJECT/"official_benchmark_camera_manifest.json").read_text(encoding="utf8"))
    scene=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
    pairs=[];missing=[];bad=[]
    for t in TIMES:
        original=FRAMES/"original"/("t%05d.png"%round(t*1000))
        native=FRAMES/"northstar"/("t%05d.png"%round((t+5)*1000))
        row={"original_time_s":t,"northstar_time_s":round(t+5,3),
             "original":str(original),"northstar":str(native)}
        if not original.is_file() or not native.is_file():
            missing.append(row)
        else:
            try:row["metrics"]=compare(original,native)
            except (OSError,ValueError,zlib.error) as ex:
                row["error"]=str(ex);bad.append(row)
        pairs.append(row)
    metric_ok=all("metrics" in row and row["metrics"]["mae"]<=0.12
                  and row["metrics"]["edge_iou"]>=0.60
                  and row["metrics"]["extra_white_fraction"]<=0.02 for row in pairs)
    marker=bool(scene.get("world_marker_resolved")
                and camera.get("source_marker_world_transform_verified")
                and camera.get("source_marker_world_rotation_verified"))
    approved=args.accept_reviewed and bool(args.reviewer_note.strip())
    status=("PASS" if not missing and not bad and metric_ok and marker and approved
            else "NOT_CAPTURED" if missing else "CAPTURE_INVALID" if bad
            else "CAMERA_UNREGISTERED" if not marker
            else "METRIC_FAIL" if not metric_ok else "AWAITING_REVIEW")
    report={"schema":"northstar.cp77.original-frame-comparison.v1",
            "status":status,"source_scene_sha256":camera["source_scene_sha256"],
            "camera_marker_world_transform_verified":marker,
            "reviewer_note":args.reviewer_note if approved else None,
            "pairs":pairs,"missing_pairs":len(missing),
            "invalid_pairs":len(bad),"metric_thresholds":{
                "max_mae":0.12,"min_edge_iou":0.60,"max_extra_white":0.02},
            "note":"Original game screenshots required; no generated substitutes."}
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"reference_frame_comparison.json").write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({"status":status,"pairs":len(pairs),"missing":len(missing),
                      "invalid":len(bad),"marker_verified":marker},
                     ensure_ascii=False,indent=2))
    return 0 if status=="PASS" else 2

if __name__=="__main__":
    raise SystemExit(main())
