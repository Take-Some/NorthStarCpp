#!/usr/bin/env python3
"""Verify *actual* renderer-owned Living Roads NPC GPU frames and provenance.

This is an automated pixel/liveness/visible-feet gate, NOT an assertion of
perfect RED4 shader equivalence, cloth intersection or foot IK.
"""
from __future__ import annotations
from pathlib import Path
import hashlib,json,struct,sys
ROOT=Path(__file__).resolve().parents[2]
CAPTURES=ROOT/"out/build/npc_gpu_qa/living_roads"
OUT=ROOT/"out/qa/cp77_real_variants"
NAMES=("female_corporate_01","female_casual_02",
       "female_streetworn_01","female_punk_01")
PNG_HEADER=b"P6\n"
def frame(filename:Path):
    with filename.open("rb") as f:
        header=f.readline()
        if header!=PNG_HEADER:raise ValueError("GPU capture is not PPM/P6")
        size=f.readline().split()
        maximum=f.readline()
        if len(size)!=2 or maximum!=b"255\n":
            raise ValueError("Invalid GPU capture header")
        w,h=map(int,size)
        if not (320<=w<=4096 and 200<=h<=2160):
            raise ValueError("Invalid GPU framebuffer dimensions")
        pixels=f.read()
    if len(pixels)!=w*h*3:raise ValueError("GPU capture was truncated")
    return w,h,pixels
def changed(first,second,threshold=24):
    w,h,a=first
    if (w,h)!=(second[0],second[1]):raise ValueError("GPU captures mismatch dimensions")
    b=second[2]
    return sum(sum(abs(a[i+j]-b[i+j]) for j in range(3))>threshold
               for i in range(0,len(a),3))
def foreground_bounds(captured):
    w,h,data=captured
    left=w//5
    right=w-w//5
    lo_x,lo_y=w,h
    hi_x=hi_y=-1
    qualifying=0
    # Background/ground is row-constant; compare the actor to the same row
    # at x=10. Ignore skies, floor and sun because they fill entire rows.
    for y in range(h):
        origin=(y*w+10)*3
        baseline=data[origin:origin+3]
        hits=0
        lower=right
        upper=left
        for x in range(left,right):
            offset=(y*w+x)*3
            delta=sum(abs(data[offset+c]-baseline[c]) for c in range(3))
            if delta>90:
                hits+=1
                lower=min(lower,x)
                upper=max(upper,x)
        if hits>=4:
            lo_y=min(lo_y,y);hi_y=max(hi_y,y)
            lo_x=min(lo_x,lower);hi_x=max(hi_x,upper)
            qualifying+=hits
    if hi_y<lo_y:raise ValueError("No actual actor pixels in GPU frame")
    return {"left":lo_x,"top":lo_y,"right":hi_x,"bottom":hi_y,
            "foreground_pixels":qualifying,
            "frame_bottom_ratio":round(hi_y/h,4)}
def main():
    layer=OUT/"native_source_layer_report.json"
    if not layer.is_file():raise FileNotFoundError("Native RED4 layer audit missing")
    provenance=json.loads(layer.read_text("utf8"))
    if set(provenance["variants"])!=set(NAMES):
        raise ValueError("Incomplete masked material provenance")
    results={}
    for slug in NAMES:
        kinds=("idle","walk","run","evening")
        paths={kind:CAPTURES/(slug+"_"+kind+".ppm") for kind in kinds}
        if any(not f.is_file() for f in paths.values()):
            raise FileNotFoundError("A GPU pose/lighting frame is missing: "+slug)
        frames={kind:frame(paths[kind]) for kind in kinds}
        if len({(f[0],f[1]) for f in frames.values()})!=1:
            raise ValueError("Dissimilar camera resolution across poses")
        differences={
            "idle_to_walk":changed(frames["idle"],frames["walk"]),
            "idle_to_run":changed(frames["idle"],frames["run"]),
            "idle_to_evening":changed(frames["idle"],frames["evening"])}
        if differences["idle_to_walk"]<=1800 or differences["idle_to_run"]<=1800:
            raise ValueError("NPC did not deform between real GPU animation frames: "+slug)
        if differences["idle_to_evening"]<=1800:
            raise ValueError("No lighting change between GPU captures: "+slug)
        silhouettes={kind:foreground_bounds(frames[kind]) for kind in kinds}
        if silhouettes["idle"]["frame_bottom_ratio"]<.82:
            raise ValueError("NPC boots are occluded by the QA reference ground: "+slug)
        if silhouettes["idle"]["foreground_pixels"]<6000:
            raise ValueError("Source model is too small/unlit in the real GPU capture")
        results[slug]={
            "frame_files":{kind:str(path) for kind,path in paths.items()},
            "sha256":{kind:hashlib.sha256(path.read_bytes()).hexdigest()
                      for kind,path in paths.items()},
            "resolution":[frames["idle"][0],frames["idle"][1]],
            "silhouettes":silhouettes,
            "changed_pixels":differences,
            "original_masked_materials":len(
                provenance["variants"][slug]["distinct_materials"]),
            "renderer_owned_frames":True,
            "pose_pixel_acceptance":True,
            "manual_seam_clipping_hair_review":"pending",
        }
        print("PASS",slug,"feet_frame_ratio",
              silhouettes["idle"]["frame_bottom_ratio"],
              "GPU changed",differences,flush=True)
    result={"schema":"northstar.living_roads.source_npc_gpu_visual.v1",
            "backend":"Viewport::request_scene_frame_capture + renderer readback",
            "conditions":["solar-noon","18:00","idle","walk","run"],
            "original_RED4_native_masked_source":True,
            "full_RED4_microblend_parity":False,
            "all_20_RED4_layers_live":False,
            "manual_closeup_appearance_accepted":False,
            "frame_evidence":results}
    OUT.mkdir(parents=True,exist_ok=True)
    outfile=OUT/"gpu_visual_acceptance.json"
    outfile.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n","utf8")
    print("GPU_VISUAL_EVIDENCE",outfile,"4/4",flush=True)
    return 0
if __name__=="__main__":
    sys.exit(main())
