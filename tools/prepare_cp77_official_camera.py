#!/usr/bin/env python3
"""Extract preview replay from the *original* Cyberpunk built-in benchmark camera.

Inputs come from GameVersion 2500 RED4 scnSceneResource and scnRidResource.
The two cameraAnimationLOD trajectories have only three low-LOD poses each.
The full animation's SIMD buffers still require decoding. Accordingly this
preview is NOT marketed as a pixel-/frame-exact original camera replay.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SRC=PROJECT/"benchmark_game_original"
SCENE=SRC/"base/streaming/test/benchmark/benchmark_scene.scene.json"
RID=SRC/"base/animations/quest_custom/player_benchmark/player_benchmark.scenerid.json"
OUT=PROJECT/"assets/cinematics/cyberpunk_official_benchmark_preview.camera-cutscene.json"
REPORT=PROJECT/"official_benchmark_camera_manifest.json"
# Approximate bar location for preview only; full precision requires resolution
# of #benchmark_sm_scene through the original REDengine node-reference tables.
RED_MARKER_ESTIMATE=(-1260.774536,-981.771790,11.589195)
NORTHSTAR_WORLD_ORIGIN=(-1260.0,-989.0,12.0)

def red_to_northstar(world):
    x,y,z=world
    a,b,c=NORTHSTAR_WORLD_ORIGIN
    return (x-a,z-c,-(y-b))

def view(q):
    x=float(q["i"]);y=float(q["j"]);z=float(q["k"]);w=float(q["r"])
    # REDengine camera local +Y baseline, converted to NorthStar's Y-up.
    # Orientation calibration must be compared against the game capture.
    dx=2*(x*y-z*w)
    dy=1-2*(x*x+z*z)
    dz=2*(y*z+x*w)
    vec=(dx,dz,-dy)
    norm=math.sqrt(sum(a*a for a in vec))
    return tuple(v/norm for v in vec)

def key(sample):
    p=sample["transform"]["position"]
    local=[float(p[s]) for s in "XYZ"]
    world=tuple(RED_MARKER_ESTIMATE[i]+local[i] for i in range(3))
    ns=red_to_northstar(world)
    direction=view(sample["transform"]["orientation"])
    fov=55.873291
    return {
        "time":round(float(sample["time"]),6),
        "position":[round(v,6) for v in ns],
        "yaw":round(math.atan2(direction[0],direction[2]),8),
        "pitch":round(math.asin(max(-1.,min(1.,direction[1]))),8),
        "roll":0,
        "fov_y_degrees":fov,"near":.06,"far":700
    }

def write():
    scene=json.loads(SCENE.read_text(encoding="utf-8"))["Data"]["RootChunk"]
    rid=json.loads(RID.read_text(encoding="utf-8"))["Data"]["RootChunk"]
    refs=scene["resouresReferences"]["ridCameraAnimations"]
    anims=rid["cameras"][0]["animations"]
    if len(refs)!=2 or len(anims)!=2:
        raise RuntimeError("Unexpected original benchmark camera animation layout")
    events=[]
    for node in scene["sceneGraph"]["Data"]["graph"]:
        for item in node.get("Data",{}).get("events",[]):
            d=item.get("Data",{})
            if d.get("$type")=="scneventsPlayRidCameraAnimEvent":
                events.append(d)
    if len(events)!=2:
        raise RuntimeError("Expected two original REDengine camera events")
    shots=[]
    provenance=[]
    for i,(original,anim) in enumerate(zip(events,anims)):
        duration=int(original["duration"])/1000.0
        keys=[key(s) for s in anim["cameraAnimationLOD"]["trajectory"]["Elements"]]
        if len(keys)<2 or not math.isclose(keys[-1]["time"],duration,abs_tol=.001):
            raise RuntimeError("Unexpected RED4 camera trajectory timebase")
        # RED4 stores the last low-LOD pose at 34.7333336s while the scene
        # event is 34733ms. The NorthStar validator requires the terminal
        # key to be within the authored shot duration (not 0.33ms past it).
        keys[-1]["time"]=round(duration,6)
        fov=float(anim["cameraAnimationLOD"]["tracks"]["Elements"][0]["Elements"][1])
        for k in keys:k["fov_y_degrees"]=fov
        shots.append({
            "name":f"original_benchmark_camera_{i+1}",
            "duration":duration,
            "transition_seconds":0,
            "track":{"schema":1,"keyframes":keys}
        })
        provenance.append({
            "original_event_id":original["id"]["id"],
            "start_ms":int(original["startTime"]),
            "duration_ms":int(original["duration"]),
            "cameraRef":original["cameraRef"]["$value"],
            "animOriginMarker":original["animOriginMarker"]["nodeRef"]["$value"],
            "camera_animation_tag":anim["tag"]["signature"]["$value"],
            "camera_motion_sample_count":len(keys),
            "camera_simd_present":bool(anim["animation"]["Data"].get("defferedBuffer")),
            "source_fov_y_degrees":fov
        })
    total=sum(s["duration"] for s in shots)
    # Important: in the original there is a hard camera cut at t=0.
    # The second camera event starts at 35.2s without an authored transition.
    scene_preview={
        "schema":1,"space":"world","shots":shots,
        "tracks":[
            {"type":"event","name":"benchmark","keys":[
                {"time":0,"target":"benchmark","action":"phase","value":"warmup"},
                {"time":5,"target":"benchmark","action":"phase","value":"capture_begin"},
                {"time":shots[0]["duration"],"target":"benchmark",
                 "action":"shot","value":"original_benchmark_camera_2"},
                {"time":round(total-.05,4),"target":"benchmark",
                 "action":"phase","value":"capture_end"}
            ]},
            {"type":"lens","name":"neutral_benchmark","keys":[
                {"time":0,"focus_m":20,"aperture_f":8,"exposure_ev":0,
                 "motion_blur":0,"letterbox":0,"dof_strength":0},
                {"time":round(total,4),"focus_m":20,"aperture_f":8,
                 "exposure_ev":0,"motion_blur":0,"letterbox":0,"dof_strength":0}
            ]}
        ]
    }
    OUT.parent.mkdir(parents=True,exist_ok=True)
    OUT.write_text(json.dumps(scene_preview,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    report={
        "schema":"northstar.cp77.benchmark-camera-source.v1",
        "original_game_benchmark_scene":"base\\streaming\\test\\benchmark\\benchmark_scene.scene",
        "original_camera_animation":"base\\animations\\quest_custom\\player_benchmark\\player_benchmark.scenerid",
        "original_world":"03_night_city",
        "original_camera_marker":"#benchmark_sm_scene",
        "original_camera_ref":"#benchmark_camera",
        "original_duration_seconds":total,
        "camera_events":provenance,
        "preview_camera_cutscene":str(OUT.relative_to(PROJECT)).replace("\\","/"),
        "full_simd_animation_decoded":False,
        "source_marker_world_transform_verified":False,
        "preview_marker_red4_xyz_estimate":RED_MARKER_ESTIMATE,
        "preview_local_origin_red4_xyz":NORTHSTAR_WORLD_ORIGIN,
        "camera_orientation_gpu_validated":False,
        "source_scene_sha256":hashlib.sha256(SCENE.read_bytes()).hexdigest(),
        "source_rid_sha256":hashlib.sha256(RID.read_bytes()).hexdigest(),
        "camera_preview_warning":"Only low-LOD trajectory samples, not full SIMD camera animation. Needs calibration."
    }
    REPORT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    # Project entrypoint: use canonical @northstar/engine CameraCutscene wrapper,
    # reusing previously tested benchmarking control / elapsed-time readout.
    sys.path.insert(0,str(ROOT))
    from tools.configure_cp2077_cinematic import MAIN_JS
    script=MAIN_JS.replace(
        'cinematics/street_benchmark.camera-cutscene.json',
        'cinematics/cyberpunk_official_benchmark_preview.camera-cutscene.json')
    script=script.replace('const DURATION = 35.0;',
                          f'const DURATION = {total:.6f};')
    script=script.replace('warmup=5s capture=30s','warmup=5s capture=64.9s')
    path=PROJECT/"assets/scripts/main.js"
    path.write_text(script,encoding="utf-8")
    mf=PROJECT/"northstarcpp.project.json"
    manifest=json.loads(mf.read_text("utf-8"))
    manifest["name"]="Cyberpunk 2077 — Built-in Benchmark / NorthStar"
    manifest["description"]="Authentic El Coyote Cojo REDengine geometry and selected static lights with original benchmark camera trajectory preview. Material and camera parity incomplete."
    manifest["startup_scene"]="benchmark_elcoyote.nscn"
    manifest["benchmark"]={
        "mode":"cutscene",
        "scene":"benchmark_elcoyote.nscn",
        "cutscene":"cinematics/cyberpunk_official_benchmark_preview.camera-cutscene.json",
        "duration_seconds":round(total,6),
        "warmup_seconds":5.0,
        "sampled_dt_is_gpu_time":False,
        "camera_simd_exact":False,
        "world_source":"benchmark_elcoyote_sectors",
        "original_game_benchmark":True
    }
    mf.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    # Keep game files private, but include metadata + build scripts in repo.
    return {"camera_shots":len(shots),"duration_s":total,
            "source_pose_samples":sum(len(s["track"]["keyframes"]) for s in shots),
            "native_scene":manifest["startup_scene"]}

def verify():
    a=json.loads(OUT.read_text("utf-8"))
    m=json.loads(REPORT.read_text("utf-8"))
    assert len(a["shots"])==2 and a["schema"]==1
    assert sum(len(x["track"]["keyframes"]) for x in a["shots"])==6
    assert all(all(math.isfinite(v) for v in (*k["position"],k["yaw"],k["pitch"]))
               for x in a["shots"] for k in x["track"]["keyframes"])
    assert m["full_simd_animation_decoded"] is False
    return {"verified":True,"durations":[s["duration"] for s in a["shots"]],
            "warning":"Preview trajectory only; camera SIMD not yet decoded"}
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--verify",action="store_true")
    print(json.dumps(verify() if p.parse_args().verify else write(),indent=2))
