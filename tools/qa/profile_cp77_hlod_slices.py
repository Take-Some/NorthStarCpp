#!/usr/bin/env python3
"""Matched D3D12 A/B benchmark: original HLOD preload scan vs sliced scan."""
import argparse,hashlib,json,os,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/"out/qa/cp77_opt_round6"
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--legacy",action="store_true")
    parser.add_argument("--warmup",type=int,default=240)
    parser.add_argument("--frames",type=int,default=240)
    args=parser.parse_args()
    if not 60<=args.frames<=10000 or not 0<=args.warmup<=10000:
        parser.error("Invalid frame counts")
    OUT.mkdir(parents=True,exist_ok=True)
    name="hlod_legacy" if args.legacy else "hlod_sliced"
    label=f"{name}_{args.warmup}_{args.frames}"
    report=OUT/(label+".json")
    log=OUT/(label+".stderr.log")
    scene=PROJECT/"official_benchmark.nscn"
    sha=hashlib.sha256(scene.read_bytes()).hexdigest()
    env=os.environ.copy()
    for key in ("NORTHSTARCPP_QA_RENDER_BREAKDOWN",
                "NORTHSTARCPP_QA_HLOD_PRELOAD_EVERY_FRAME",
                "NORTHSTARCPP_QA_NATIVE_MATERIAL_SINGLEFLIGHT",
                "NORTHSTARCPP_ENABLE_LAYER_STAGING_POOL"):
        env.pop(key,None)
    env.update(
        NORTHSTARCPP_RENDER_PROVIDER="d3d12",
        NORTHSTARCPP_RENDER_VSYNC="0",
        NORTHSTARCPP_RIGID_STATIC_TEXTURES="1",
        NORTHSTARCPP_ENABLE_RIGID_DRAW_INSTANCING="1",
        NORTHSTARCPP_PROFILE_FRAMES=str(args.frames),
        NORTHSTARCPP_PROFILE_WARMUP_FRAMES=str(args.warmup),
        NORTHSTARCPP_PROFILE_ALLOW_SHORT="1",
        NORTHSTARCPP_PROFILE_AUTOSTOP="1",
        NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS="1",
        NORTHSTARCPP_PROFILE_REPORT_PATH=str(report),
    )
    if args.legacy:env["NORTHSTARCPP_QA_HLOD_PRELOAD_EVERY_FRAME"]="1"
    command=[str(ROOT/"out/qa/cp77-build/northstarcpp_player.exe"),
        "--explore","--scene",str(scene),"--shared-assets",
        str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
    start=time.perf_counter()
    result=subprocess.run(command,cwd=ROOT,env=env,capture_output=True,
        text=True,encoding="utf8",errors="replace",timeout=120)
    log.write_text(result.stderr,encoding="utf8")
    profile=json.loads(report.read_text(encoding="utf8")) if report.exists() else {}
    print(json.dumps({
        "exit":result.returncode,"mode":name,
        "elapsed_s":round(time.perf_counter()-start,2),
        "scene_sha256":sha,"fps":profile.get("fps"),
        "cpu":profile.get("metrics",{}).get("frame_cpu_wall"),
        "gpu":profile.get("metrics",{}).get("gpu_frame"),
        "errors":sum("[ERROR]" in x for x in result.stderr.splitlines()),
        "report":str(report),
    },ensure_ascii=False,indent=2))
    return result.returncode
if __name__=="__main__":
    raise SystemExit(main())
