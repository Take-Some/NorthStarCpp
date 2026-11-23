"""TimeCycle release gate: exact QA evidence, never claim functional GPU smoke == parity."""
from __future__ import annotations
import json
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[2]
INPUT=ROOT/"out/qa/timecycle_nightcity"

def load(filename):
    p=INPUT/filename
    if not p.is_file():
        return None
    return json.loads(p.read_text(encoding="utf8"))

def main():
    records=[]
    for backend in ("vulkan","d3d12"):
        report=load(backend+".json")
        if not report:
            records.append({"name":backend+".frames","status":"BLOCKED","reason":"Missing runtime report"})
            continue
        profile=report.get("profile") or {}
        complete=(report.get("pass") is True and profile.get("frames")==1000 and
                  profile.get("gpu_samples",0)>=990)
        records.append({"name":backend+".frames","status":"PASS" if complete else "BLOCKED",
                        "frames":profile.get("frames"),"gpu_samples":profile.get("gpu_samples"),
                        "reason":"1,000 runtime frames with hardware timestamps" if complete else "Incomplete profile"})
        metrics=profile.get("metrics") or {}
        for metric in ("raw_frame_interval","frame_cpu_wall","gpu_frame","rendering"):
            values=metrics.get(metric) or {}
            records.append({"name":backend+"."+metric+".p95p99",
                            "status":"MEASURED" if complete else "UNVERIFIED",
                            "p95_ms":values.get("p95"),"p99_ms":values.get("p99"),
                            "note":"No frame-time budget approved; not an FPS pass criterion"})
    capture=load("gpu_visual_parity.json")
    if not capture:
        records.append({"name":"gpu.visual_parity","status":"BLOCKED",
                        "reason":"No paired GPU captures"})
    else:
        frames=capture.get("frames",[])
        key=("noon.ppm","sunset.ppm","volume-outside.ppm",
             "volume-boundary.ppm","volume-inside.ppm")
        selected=[frame for frame in frames
                  if any(frame.get("name","").endswith(k) for k in key)]
        # Interim *diagnostic* thresholds; final color-managed image reference
        # and exposure/gamma policy must be approved before certification.
        within=len(selected)>=5 and all(
            .90<=frame.get("d3d12_to_vulkan",0)<=1.10 and
            frame.get("rgb_mae",1e6)<=12.0 for frame in selected)
        records.append({"name":"gpu.visual_parity","status":"PASS" if within else "BLOCKED",
                        "pairs_total":len(frames),"key_pairs":len(selected),
                        "reason":"Uncalibrated 8-bit frames; fix Vulkan/D3D12 transfer and exposure",
                        "thresholds_diagnostic":{"brightness_ratio_min":.90,
                            "brightness_ratio_max":1.10,"rgb_mae_max":12}})
    smoke=load("milestone_smoke_results.json")
    functional={
        "sky_environment":"native.sky",
        "spatial_profiles":"native.environment_volumes",
        "vfs_contract":"scene.vfs_profile",
        "nightcity_observer_traversal":"scene.native_observer_traversal",
        "ambient_queries":"native.async_atmosphere",
        "underwater_audio_pcm":"audio.underwater_dsp_and_weather_pcm",
        "qt_timeline_offscreen":"qt.timeline_offscreen_interaction",
    }
    for key,display in functional.items():
        evidence=(smoke or {}).get("tests",{}).get(key,{})
        state=evidence.get("status","NOT_TESTED")
        records.append({"name":display,
                        "status":"PASS" if state=="PASS" else "BLOCKED",
                        "reason":"Executable regression result: "+state})
    for name in ("qt.gpu_timeline_visual_clickthrough",
                 "scene.actual_movement_volume_crossing",
                 "weather.precipitation_and_audio",
                 "underwater.postfx_gpu_captures_and_audio_filters",
                 "crash.reproducibility_and_recovery"):
        records.append({"name":name,"status":"NOT_TESTED"})
    ready=all(x["status"] in ("PASS","MEASURED") for x in records)
    output={"ready_for_release":ready,"scope":"TimeCycle / Environment Volumes",
            "policy":"Do not infer visual or audio parity from compilation and GPU smoke",
            "checks":records}
    INPUT.mkdir(parents=True,exist_ok=True)
    (INPUT/"production_gate.json").write_text(json.dumps(output,indent=2),
                                              encoding="utf8")
    for check in records:
        print(check["status"],check["name"],check.get("reason",""))
    print("READY_FOR_RELEASE=",ready)
    return 0 if ready else 3
if __name__=="__main__":
    sys.exit(main())
