#!/usr/bin/env python3
"""Author repeatable native NorthStar CameraCutscene sequences for local CP2077 QA.

No imported game asset data is committed by this script. The original-sector
flight is a *camera path*, not a claim that REDengine meshes are renderable yet.
"""
from __future__ import annotations
import argparse
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT.parent / "Projects" / "CyberpunkRendererBenchmark"
CINEMATICS = PROJECT / "assets" / "cinematics"

# Cyberpunk x,y,z -> NorthStar (x,up,z) =
# [x - origin.x, z - origin.z, y - origin.y].
RED_ORIGIN = (-1110.0, 1700.0, 12.0)
FPS_SAMPLE_START = 5.0

def camera_key(t: float, position: tuple, target: tuple, fov=63):
    dx = target[0]-position[0]
    dy = target[1]-position[1]
    dz = target[2]-position[2]
    return {
        "time": round(t, 3),
        "position": [round(v, 4) for v in position],
        "yaw": round(math.atan2(dx, dz), 7),
        "pitch": round(math.atan2(dy, math.hypot(dx, dz)), 7),
        "roll": 0,
        "fov_y_degrees": fov,
        "near": .08,
        "far": 600
    }

def shots_for(name: str):
    if name == "main":
        # Current playable, synthetic scene; route is fully visible here.
        spec = [
            ("00_warmup_street_level",5.,0.,[
                ((-4.0,2.4,-25),(-1.0,2.0,10),65),
                ((-3.2,2.8,-12),(-1.0,2.2,18),65),
                ((-2.8,3.0,-5),(-1.0,2.2,24),63)]),
            ("01_road_and_facades",8.,.5,[
                ((-3.2,2.5,-5),(0,2.4,22),67),
                ((-2.8,3.3,19),(1,4.0,40),64),
                ((-2.4,4.5,46),(1,6.0,67),61)]),
            ("02_material_closeup",6.,.5,[
                ((-7.0,4.2,13),(-8.0,5.0,24),54),
                ((-7.5,5.0,26),(-9.0,8.0,37),49),
                ((-6.0,4.8,38),(-8.0,8.0,50),54)]),
            ("03_overhead_culling",8.,.5,[
                ((-14.0,24.0,64),(0,0,30),70),
                ((0,30.0,42),(0,0,25),67),
                ((13.0,23.0,13),(0,2,0),70)]),
            ("04_reverse_shadow_reveal",8.,.5,[
                ((7.0,4.0,72),(0,3.0,55),62),
                ((6.0,5.0,42),(0,2.5,24),61),
                ((3.0,3.8,6),(0,2.5,-7),64)])
        ]
    elif name == "original":
        # Track positioned relative to an original Cyberpunk sector corridor.
        # Geometry orientation and axis mapping must match importer metadata.
        spec = [
            ("00_warmup_original_street",5.,0.,[
                ((4.0,9.0,-30),(1.0,7.0,-12),67),
                ((4.0,8.2,-18),(0,7.0,1),67),
                ((2.0,8.5,-6),(-1,8.0,15),65)]),
            ("01_asphalt_and_pavements",8.,.55,[
                ((3.5,8.0,-8),(-2,7.0,12),62),
                ((2.0,8.4,18),(-4,8.0,40),61),
                ((-1.0,10.5,45),(-5,10.0,65),59)]),
            ("02_facades_and_lighting",6.,.45,[
                ((-17.0,14.0,18),(-10,13.0,30),54),
                ((-18.0,16.0,30),(-8,14.0,38),51),
                ((-13.0,15.0,49),(-3,13.0,57),54)]),
            ("03_csm_lod_overhead",8.,.55,[
                ((-37.0,56.0,68),(0,8,30),71),
                ((1.0,59.0,32),(0,9,17),67),
                ((43.0,51.0,-3),(0,9,5),72)]),
            ("04_reverse_traffic_perspective",8.,.55,[
                ((12.0,13.0,70),(1,8,51),64),
                ((9.0,12.0,40),(0,8,16),62),
                ((6.0,10.0,-10),(2,8,-29),64)])
        ]
    else:
        raise ValueError(name)
    shots = []
    elapsed = 0.0
    for shot_name, duration, transition, endpoints in spec:
        kfs = [
            camera_key(i*duration/(len(endpoints)-1),pos,target,fov)
            for i,(pos,target,fov) in enumerate(endpoints)
        ]
        shots.append({"name":shot_name,"duration":duration,
                      "transition_seconds":transition,
                      "track":{"schema":1,"keyframes":kfs}})
        elapsed += duration
    return shots, elapsed

def write_json(path: Path, payload: dict):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(payload,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")

def make_sequence(name: str):
    shots,duration = shots_for(name)
    boundaries = []
    t = 0.0
    for i,shot in enumerate(shots):
        boundaries.append((shot["name"],t))
        t+=shot["duration"]
    timeline=[
        {"time":0., "target":"benchmark","action":"phase","value":"warmup"},
        {"time":FPS_SAMPLE_START,"target":"benchmark","action":"phase","value":"capture_begin"},
    ] + [
        {"time":round(t,4),"target":"benchmark","action":"shot","value":n}
        for n,t in boundaries[1:]
    ] + [{"time":duration-.05,"target":"benchmark","action":"phase","value":"capture_end"}]
    return {
        "schema":1,"space":"world","shots":shots,
        "tracks":[
            {"type":"event","name":"benchmark_state","keys":timeline},
            # Lens metadata intentionally uses 0 blur/DoF; these are not live
            # GPU passes in current NorthStar. Exposure is neutral throughout.
            {"type":"lens","name":"neutral_benchmark_lens","keys":[
                {"time":0,"focus_m":20,"aperture_f":8,"exposure_ev":0,
                 "motion_blur":0,"letterbox":0,"dof_strength":0},
                {"time":duration,"focus_m":20,"aperture_f":8,"exposure_ev":0,
                 "motion_blur":0,"letterbox":0,"dof_strength":0}
            ]}
        ]
    }

MAIN_JS = '''// NorthStarCpp renderer flight — project-owned orchestration, native camera.
import { Script, Factory, Camera, Input, Keys, Logger } from "@northstar/engine";

// The runtime renders one native CameraDirector cutscene rather than moving
// any fake camera model or overriding matrices in JavaScript.
const SEQUENCE = "cinematics/street_benchmark.camera-cutscene.json";
const DURATION = 35.0;
const WARMUP = 5.0;

function quantile(sorted, p) {
    if (sorted.length===0) return NaN;
    const pos=(sorted.length-1)*p, lo=Math.floor(pos), hi=Math.ceil(pos);
    return sorted[lo]+(sorted[hi]-sorted[lo])*(pos-lo);
}
class RendererFlythrough extends Script {
    #sampleDelta=[];
    #started=false;
    #reported=false;
    #paused=false;
    #lastPhase="";
    #elapsed=0;
    #restart=Input.createAction(Keys.R);
    #pause=Input.createAction(Keys.P);
    #cues=null;

    start() {
        this.#sampleDelta.length=0;
        this.#reported=false;
        this.#paused=false;
        this.#elapsed=0;
        this.#lastPhase="";
        try {
            // The stable event service is independent of the optional
            // Camera.onCue convenience wrapper (not in every SDK build).
            this.#cues=this.listen("camera.cues", payload=>{
                const cues=Array.isArray(payload) ? payload :
                    (Array.isArray(payload?.cues) ? payload.cues : [payload]);
                for(const cue of cues) {
                    if(cue?.type==="event" && cue?.target==="benchmark")
                        Logger.info("[BenchmarkCutscene] cue "+cue.action+"="+cue.value);
                }
            });
            // Immediate handoff gives identical opening camera without an
            // FPS camera blend; avoids timestamp contamination on entry.
            const ok=Camera.playCutscene(SEQUENCE,{
                loop:false,entrySeconds:0,exitSeconds:0
            });
            if (ok===false) throw new Error("Native CameraDirector declined cutscene");
            this.#started=true;
            Logger.info("[BenchmarkCutscene] start path="+SEQUENCE+
                " warmup=5s capture=30s; R=replay, P=pause");
        }catch(error) {
            this.#started=false;
            Logger.warn("[BenchmarkCutscene] failed to start: "+String(error));
        }
    }
    update(dt) {
        if(this.#restart.pressed()) {
            try{ Camera.stopCutscene(0); Camera.playCutscene(SEQUENCE,{
                loop:false,entrySeconds:0,exitSeconds:0
            });this.#sampleDelta=[];this.#reported=false;this.#elapsed=0;
            this.#lastPhase="";this.#started=true;this.#paused=false;
            Logger.info("[BenchmarkCutscene] replay"); }
            catch(error){Logger.warn("[BenchmarkCutscene] replay: "+String(error));}
            return;
        }
        if(this.#pause.pressed() && this.#started) {
            this.#paused=!this.#paused;
            Camera.pauseCutscene(this.#paused);
            Logger.info("[BenchmarkCutscene] paused="+this.#paused);
        }
        if(!this.#started || this.#paused) return;
        let state;
        try{ state=Camera.cutsceneState(); }
        catch(error){Logger.warn("[BenchmarkCutscene] state: "+String(error));return;}
        if(!state) return;
        if(!state.active) {
            if(!this.#reported) this.#report();
            return;
        }
        const t=Number(state.time);
        if(Number.isFinite(t)) this.#elapsed=t;
        const phase=t < WARMUP ? "warmup" : (t < DURATION ? "capture" : "complete");
        if(phase!==this.#lastPhase) {
            this.#lastPhase=phase;
            Logger.info("[BenchmarkCutscene] phase="+phase+
                " shot="+String(state.shot??"")+
                " timeline="+this.#elapsed.toFixed(3));
        }
        // This is the main-thread script update delta, NOT a GPU timestamp.
        // Do not market these values as GPU frame times. VSync and a fixed
        // simulation clock may make this unsuitable for hardware comparison.
        if(Number.isFinite(dt) && dt>0 && dt<.5 && phase==="capture")
            this.#sampleDelta.push(dt*1000);
        if((!state.active || t>=DURATION-.05) && !this.#reported) this.#report();
    }
    #report() {
        this.#reported=true;
        const a=this.#sampleDelta.slice().sort((x,y)=>x-y);
        if(a.length===0){Logger.warn("[BenchmarkCutscene] No script delta samples");return;}
        const mean=a.reduce((s,v)=>s+v,0)/a.length;
        const p50=quantile(a,.50),p95=quantile(a,.95),p99=quantile(a,.99);
        const lowFps=1000/quantile(a,.99);
        Logger.info("[BenchmarkCutscene] update-dt-only frameCount="+a.length+
            " meanMs="+mean.toFixed(3)+" p50Ms="+p50.toFixed(3)+
            " p95Ms="+p95.toFixed(3)+" p99Ms="+p99.toFixed(3)+
            " approx1PercentLowFps="+lowFps.toFixed(2)+
            " NOTE=not_GPU_timestamps");
    }
    stop() {
        if(this.#started && !this.#reported) this.#report();
        try { Camera.stopCutscene(0); } catch(_) {}
        if(typeof this.#cues==="function") this.#cues();
        this.#cues=null;
        this.#started=false;
        this.#restart.reset();this.#pause.reset();
    }
    onDestroy() { this.stop(); }
}
Factory.script(RendererFlythrough);
'''

def run():
    if not PROJECT.is_dir():
        raise RuntimeError("Benchmark project does not exist; create it first")
    for name,filename in (("main","street_benchmark.camera-cutscene.json"),
                          ("original","nightcity_original.camera-cutscene.json")):
        write_json(CINEMATICS / filename,make_sequence(name))
    script = PROJECT / "assets" / "scripts" / "main.js"
    script.parent.mkdir(parents=True,exist_ok=True)
    script.write_text(MAIN_JS,encoding="utf-8")
    manifest_file=PROJECT / "northstarcpp.project.json"
    manifest=json.loads(manifest_file.read_text(encoding="utf-8"))
    manifest["scripting"]={"runtime":"V8","entry":"scripts/main.js"}
    manifest["description"]="CameraDirector/Sequencer flythrough benchmark (synthetic street; original Night City sector reference staged separately)"
    manifest["benchmark"]={
        "mode":"cutscene","scene":"main.nscn","cutscene":"cinematics/street_benchmark.camera-cutscene.json",
        "duration_seconds":35,"warmup_seconds":FPS_SAMPLE_START,
        "sampled_dt_is_gpu_time":False,
        "original_world_cutscene":"cinematics/nightcity_original.camera-cutscene.json",
        "original_world_source":"nightcity_street_original"
    }
    write_json(manifest_file,manifest)
    validate()
    print(json.dumps({"ok":True, "cinematics":2, "duration_seconds":35,
                      "original_sector_source":str(PROJECT/"nightcity_street_original"),
                      "entry_script":str(script)},indent=2))

def validate():
    for file in (CINEMATICS / "street_benchmark.camera-cutscene.json",
                 CINEMATICS / "nightcity_original.camera-cutscene.json"):
        sequence=json.loads(file.read_text(encoding="utf-8"))
        assert sequence["schema"]==1 and sequence["space"]=="world"
        t=0.0
        for shot in sequence["shots"]:
            keys=shot["track"]["keyframes"]
            assert shot["duration"]>0 and len(keys)>=2 and keys[0]["time"]==0
            assert keys[-1]["time"]==shot["duration"]
            assert all(keys[i]["time"]<keys[i+1]["time"] for i in range(len(keys)-1))
            assert all(math.isfinite(x) for k in keys for x in
                       (*k["position"],k["yaw"],k["pitch"]))
            assert 20<=keys[0]["fov_y_degrees"]<=100
            t+=shot["duration"]
        assert math.isclose(t,35.)
    meta=json.loads((PROJECT/"northstarcpp.project.json").read_text("utf-8"))
    assert (PROJECT/"assets"/meta["scripting"]["entry"]).is_file()

if __name__ == "__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--verify",action="store_true")
    args=ap.parse_args()
    if args.verify:
        validate();print("Cutscene tracks and script: verified")
    else:run()
