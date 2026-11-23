#!/usr/bin/env python3
"""Decode authentic 30Hz RED4 SIMD benchmark camera from player_benchmark.scenerid.

The RED4 animAnimationBufferSimd layout (confirmed on both actual source takes):
  numFrames * 24: 3 quantized quaternion vector channels, 8-byte SIMD lanes
  numFrames * 48: 3 float32 translation channels, 16-byte SIMD lanes
  numFrames * 32 + 32: extra tracks and alignment (not camera motion)
The quaternion is a 16-bit quantized positive-w compact quaternion:
  v_i = (u16_i - 32768) / 32768
  w = 1 - dot(v,v); xyz = v * sqrt(2 - dot(v,v))
The sign of quaternions is arbitrary; q and -q represent the same orientation.

The full source relative camera motion is decoded. The transform of RED marker
#benchmark_sm_scene into the streamed world is NOT yet independently verified.
"""
from __future__ import annotations
import argparse
import base64
import hashlib
import json
import math
from pathlib import Path
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SRC=PROJECT/"benchmark_game_original/base/animations/quest_custom/player_benchmark/player_benchmark.scenerid.json"
OUT=PROJECT/"assets/cinematics/cp77_official_benchmark.camera-cutscene.json"
REPORT=PROJECT/"official_benchmark_camera_manifest.json"
ORIGIN_RED=(-1260.774536,-981.771790,11.589195)
MARKER_RED_ESTIMATE=ORIGIN_RED
sys.path.insert(0,str(ROOT))
from tools.qa.cp77_camera_registration import probe, registered_pose, rotate

def source_marker(paths):
    if not paths:
        return None
    report=probe(paths)
    if report["status"]!="SOURCE_RESOLVED":
        raise ValueError("Original marker world transform not uniquely resolved: "+
                         report["status"])
    return report["candidates"][0]

def position_ns(local):
    # RED4 local X,Y,Z -> NorthStar X,Z,-Y, subject to unverified
    # marker world position and world rotation.
    marker=[MARKER_RED_ESTIMATE[i]-ORIGIN_RED[i] for i in range(3)]
    local=[local[i]+marker[i] for i in range(3)]
    return [local[0],local[2],-local[1]]

def unpack_frame(data,frame,n):
    quat=[]
    for channel in range(3):
        u=struct.unpack_from("<H",data,frame*24+8*channel)[0]
        quat.append((u-32768.)/32768.)
    v2=sum(v*v for v in quat)
    if not 0.<=v2<=1.0001:
        raise ValueError(f"Corrupt RED4 quaternion at frame {frame}: {v2}")
    w=1.-v2
    factor=math.sqrt(max(0.,2.-v2))
    q=[v*factor for v in quat]+[w]
    norm=math.sqrt(sum(x*x for x in q))
    q=[v/norm for v in q]
    pos=[struct.unpack_from("<f",data,n*24+frame*48+8+16*channel)[0]
         for channel in range(3)]
    if not all(math.isfinite(x) for x in pos):
        raise ValueError(f"Nonfinite camera position at frame {frame}")
    return q,pos

def forward(q):
    x,y,z,w=q
    # REDengine camera optical axis is local +Y.
    dx=2*(x*y-z*w)
    dy=1.-2*(x*x+z*z)
    dz=2*(y*z+x*w)
    v=(dx,dz,-dy)
    length=math.sqrt(sum(x*x for x in v))
    return tuple(x/length for x in v)

def camera_roll(q, direction):
    # Source local +Z is the camera-up axis in RED4. Preserve banking.
    ru=rotate(q,(0.,0.,1.))
    up=(ru[0],ru[2],-ru[1])
    world_up=(0.,1.,0.)
    projected=tuple(world_up[i]-direction[i]*direction[1] for i in range(3))
    norm=math.sqrt(sum(v*v for v in projected))
    if norm < 1e-6:
        return 0.0  # singular at straight-up/down; GPU acceptance still required
    ref=tuple(v/norm for v in projected)
    cross=(ref[1]*up[2]-ref[2]*up[1],
           ref[2]*up[0]-ref[0]*up[2],
           ref[0]*up[1]-ref[1]*up[0])
    return math.atan2(sum(cross[i]*direction[i] for i in range(3)),
                      sum(ref[i]*up[i] for i in range(3)))

def pose(q,pos,time,fov,marker=None):
    if marker is None:
        ns=position_ns(pos)
        world_q=q
    else:
        ns,world_q=registered_pose(marker,q,pos)
    direction=forward(world_q)
    return {
        "time":round(time,7),
        "position":[round(x,7) for x in ns],
        "yaw":round(math.atan2(direction[0],direction[2]),9),
        "pitch":round(math.asin(max(-1.,min(1.,direction[1]))),9),
        "roll":round(camera_roll(world_q,direction),9),
        "fov_y_degrees":round(fov,6),
        "near":0.06,"far":700.0
    }

def parse(marker=None):
    d=json.loads(SRC.read_text(encoding="utf-8"))["Data"]["RootChunk"]
    tracks=d["cameras"][0]["animations"]
    if len(tracks)!=2:raise ValueError(f"Expected two benchmark camera takes, got {len(tracks)}")
    decoded=[]
    qa=[]
    for index,take in enumerate(tracks):
        anim=take["animation"]["Data"]
        raw=base64.b64decode(anim["defferedBuffer"]["Bytes"],validate=True)
        n=int(anim["numFrames"])
        if n<2 or len(raw)!=n*104+32 or anim["quantizationBits"]!=16:
            raise ValueError("Unexpected original RED4 SIMD layout: do not guess")
        duration=(n-1)/30.
        if not math.isclose(duration,float(anim["duration"]),abs_tol=.00005):
            raise ValueError("Original camera timebase not 30Hz")
        src_lod=take["cameraAnimationLOD"]["trajectory"]["Elements"]
        src_fov=float(take["cameraAnimationLOD"]["tracks"]["Elements"][0]["Elements"][1])
        frames=[]
        source_q=[]
        for frame in range(n):
            q,xyz=unpack_frame(raw,frame,n)
            frames.append(pose(q,xyz,frame/30.,src_fov,marker))
            source_q.append(q)
        exact_error=0.;quat_error=0.
        for sample,frame in zip(src_lod,[0,(n-1)//2,n-1]):
            q,xyz=unpack_frame(raw,frame,n)
            p=sample["transform"]["position"]
            expected=[float(p[k]) for k in "XYZ"]
            exact_error=max(exact_error,max(abs(a-b) for a,b in zip(xyz,expected)))
            rotation=sample["transform"]["orientation"]
            src=[float(rotation[k]) for k in ("i","j","k","r")]
            # q and -q are equivalent
            inner=abs(sum(a*b for a,b in zip(q,src)))
            quat_error=max(quat_error,2*math.acos(max(-1.,min(1.,inner))))
        if exact_error>.00001 or quat_error>.001:
            raise ValueError(f"RED4 SIMD decoding mismatches source LOD pose: {exact_error},{quat_error}")
        qa.append({"take":index,"frames":n,"duration_s":duration,
                   "max_lod_position_error_m":exact_error,
                   "max_lod_quaternion_angle_error_rad":quat_error,
                   "raw_bytes":len(raw),"original_fov_y":src_fov})
        decoded.append({"name":f"{index+1:02d}_original_benchmark_motion",
                        "duration":round(duration,7),"transition_seconds":0.,
                        "track":{"schema":1,"keyframes":frames}})
    return decoded,qa

def run(verify_only=False, marker_paths=None):
    existing=json.loads(REPORT.read_text(encoding="utf-8"))
    if not marker_paths and existing.get("source_marker_world_transform_verified"):
        provenance=existing.get("source_marker_provenance")
        if not provenance or not provenance.get("source_path"):
            raise ValueError("Registered marker has no source provenance")
        saved=Path(provenance["source_path"])
        if not saved.is_absolute():saved=ROOT/saved
        if not saved.is_file() or hashlib.sha256(saved.read_bytes()).hexdigest()!=provenance.get("source_sha256"):
            raise ValueError("Registered source marker hash mismatch; original asset changed")
        marker_paths=[saved]
    marker=source_marker(marker_paths)
    shots,qa=parse(marker)
    duration=sum(s["duration"] for s in shots)
    if verify_only:
        data=json.loads(OUT.read_text(encoding="utf-8"))
        source=data["shots"][1:]
        if sum(len(s["track"]["keyframes"]) for s in source)!=sum(q["frames"] for q in qa):
            raise ValueError("Native cutscene does not match original SIMD counts")
        for expected,actual in zip(shots,source):
            e=expected["track"]["keyframes"]
            a=actual["track"]["keyframes"]
            # Positional and rotational verification, not just frame counts.
            if len(e)!=len(a):
                raise ValueError("Camera take sample length differs")
            for index,(expected_frame,actual_frame) in enumerate(zip(e,a)):
                for key in ("position","yaw","pitch","roll","fov_y_degrees"):
                    x=expected_frame[key];y=actual_frame[key]
                    if isinstance(x,list):
                        valid=all(abs(u-v)<1e-5 for u,v in zip(x,y))
                    else:
                        valid=abs(x-y)<1e-5
                    if not valid:
                        raise ValueError(f"Native camera sample mismatch take={expected['name']} frame={index} key={key}")
        return {"verified":True,"source_frames":sum(q["frames"] for q in qa),
                "marker_registered":marker is not None,
                "source_times":[q["duration_s"] for q in qa],"qa":qa}
    existing_manifest=json.loads(REPORT.read_text(encoding="utf-8"))
    if existing_manifest.get("source_marker_world_transform_verified") and marker is None:
        raise ValueError("Refusing to overwrite registered camera with approximate trajectory")
    document=json.loads(OUT.read_text(encoding="utf-8"))
    if len(document["shots"])!=3 or not document["shots"][0]["name"].startswith("00_"):
        raise ValueError("Unexpected benchmark cutscene structure; refusing overwrite")
    # Warmup renders at the authentic take-1 opening pose, no camera jump.
    warmup=document["shots"][0]
    first=shots[0]["track"]["keyframes"][0]
    warmup["track"]["keyframes"]=[
        {**first,"time":0.},
        {**first,"time":warmup["duration"]}]
    document["shots"]=[warmup,*shots]
    # Preserve historical file and provenance before overwriting.
    backup=OUT.with_suffix(".approximate.backup.json")
    if not backup.exists():backup.write_bytes(OUT.read_bytes())
    OUT.write_text(json.dumps(document,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    manifest=json.loads(REPORT.read_text(encoding="utf-8"))
    manifest.update({
        "full_simd_animation_decoded":True,
        "source_camera_frames":sum(q["frames"] for q in qa),
        "source_camera_frequency_hz":30,
        "camera_animation_decode_qa":qa,
        "source_marker_world_transform_verified":marker is not None,
        "camera_orientation_gpu_validated":False,
        "source_marker_translation_assumed_red4_xyz":None if marker else list(MARKER_RED_ESTIMATE),
        "source_marker_world_rotation_verified":marker is not None,
        "source_marker_provenance":marker,
        "camera_preview_warning":("Marker source resolved; GPU reference-frame validation still required."
            if marker else "Authentic RED4 30Hz camera relative motion only; source marker world transform unverified."),
        "canonical_camera_cutscene":"assets/cinematics/cp77_official_benchmark.camera-cutscene.json",
        "canonical_camera_sha256":hashlib.sha256(OUT.read_bytes()).hexdigest()
    })
    for event,q in zip(manifest.get("camera_events",[]),qa):
        event["camera_motion_sample_count"]=q["frames"]
    REPORT.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    if marker is not None:
        # Registration must be propagated to the scene and project quality gate.
        scene_path=PROJECT/"official_benchmark_manifest.json"
        scene=json.loads(scene_path.read_text(encoding="utf-8"))
        scene["world_marker_resolved"]=True
        scene["world_marker_provenance"]=marker
        scene_path.write_text(json.dumps(scene,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
        project_path=PROJECT/"northstarcpp.project.json"
        project=json.loads(project_path.read_text(encoding="utf-8"))
        project["benchmark"]["source_camera_marker_world_transform_verified"]=True
        project_path.write_text(json.dumps(project,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {"status":"decoded","source_camera_frames":sum(q["frames"] for q in qa),
            "duration_seconds":duration,"qa":qa,"scene_marker_verified":marker is not None}

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--verify",action="store_true")
    p.add_argument("--marker-source",type=Path,action="append",
                   help="Original decoded source JSON containing exact marker NodeRef and transform")
    args=p.parse_args()
    print(json.dumps(run(args.verify,args.marker_source),ensure_ascii=False,indent=2))
