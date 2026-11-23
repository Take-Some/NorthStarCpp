#!/usr/bin/env python3
"""Choose the original-asset Cyberpunk built-in benchmark as NorthStar startup.

Only switches project configuration and the existing JS CameraDirector replay.
No original REDengine binary assets are distributed or moved into Git.
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import re
import sys
ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SCENE=PROJECT/"official_benchmark.nscn"
CAMERA=PROJECT/"assets/cinematics/cp77_official_benchmark.camera-cutscene.json"
TEXTURE=PROJECT/"assets/textures/cp77_official.ytd"
MATERIAL=PROJECT/"assets/materials/cp77_official.ymat"
SCRIPT=PROJECT/"assets/scripts/main.js"
CONFIG=PROJECT/"northstarcpp.project.json"

def main():
    for file in (SCENE,CAMERA,TEXTURE,MATERIAL,SCRIPT,CONFIG,
                 PROJECT/"official_benchmark_manifest.json",
                 PROJECT/"official_benchmark_texture_manifest.json"):
        if not file.is_file():
            raise RuntimeError(f"Official benchmark dependency missing: {file}")
    sys.path.insert(0,str(ROOT))
    from tools.dev.scene_binary import validate_nef8_scene
    scene_count=validate_nef8_scene(SCENE.read_bytes())
    report=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf-8"))
    tex_report=json.loads((PROJECT/"official_benchmark_texture_manifest.json").read_text(encoding="utf-8"))
    if scene_count != report["native_scene_records"] or tex_report["texture_count"]<1:
        raise RuntimeError("Source scene or texture manifest mismatch")
    cutscene=json.loads(CAMERA.read_text(encoding="utf-8"))
    shots=cutscene["shots"]
    duration=sum(float(s["duration"]) for s in shots)
    if len(shots)<2 or duration<=30 or any(s["track"]["keyframes"][-1]["time"]>s["duration"]+.0001 for s in shots):
        raise RuntimeError("Invalid native camera shot lengths")
    script=SCRIPT.read_text(encoding="utf-8")
    # Avoid updating unrelated project scripts.
    if 'const SEQUENCE = ' not in script or 'const DURATION = ' not in script:
        raise RuntimeError("Benchmark controller changed; refusing unsafe replacement")
    script,count=re.subn(r'const SEQUENCE = "[^"]+";',
        'const SEQUENCE = "cinematics/cp77_official_benchmark.camera-cutscene.json";',script,count=1)
    if count!=1:raise RuntimeError("Camera script ref not replaced exactly once")
    script,count=re.subn(r'const DURATION = [0-9.]+;',
        f'const DURATION = {duration:.6f};',script,count=1)
    if count!=1:raise RuntimeError("Camera duration not replaced exactly once")
    script=script.replace('warmup=5s capture=64.9s','warmup=5s capture=69.9s')
    cfg=json.loads(CONFIG.read_text(encoding="utf-8"))
    cfg["startup_scene"]="official_benchmark.nscn"
    cfg["description"]="Built-in Cyberpunk 2077 benchmark near El Coyote Cojo: original geometry, selected XBM textures and light positions; incomplete REDengine material/camera parity"
    cfg["benchmark"]={
        "mode":"cutscene",
        "scene":"official_benchmark.nscn",
        "cutscene":"cinematics/cp77_official_benchmark.camera-cutscene.json",
        "duration_seconds":round(duration,6),
        "warmup_seconds":5,
        "source_camera_samples":report["camera"]["source_samples"],
        "source_camera_simd_exact":False,
        "source_game_asset_rights":"private-local-only",
        "gpu_timestamps_captured":False,
        "source_geometry_scope":"partial","original_texture_scope":"partial",
    }
    SCRIPT.write_text(script,encoding="utf-8")
    CONFIG.write_text(json.dumps(cfg,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    runner=PROJECT/"run.cmd"
    runner.write_bytes((
        '@echo off\r\n'
        'setlocal\r\n'
        'for %%I in ("%~dp0..\\..") do set "ROOT=%%~fI"\r\n'
        'if not defined NORTHSTARCPP_PLAYER_EXE set "NORTHSTARCPP_PLAYER_EXE=%ROOT%\\out\\build\\northstarcpp_player.exe"\r\n'
        'if not exist "%NORTHSTARCPP_PLAYER_EXE%" (echo Missing Player executable & exit /b 2)\r\n'
        'if not defined NORTHSTARCPP_RENDER_PROVIDER set "NORTHSTARCPP_RENDER_PROVIDER=d3d12"\r\n'
        'if not defined NORTHSTARCPP_PHYSICS_PROVIDER set "NORTHSTARCPP_PHYSICS_PROVIDER=jolt"\r\n'
        'cd /d "%ROOT%"\r\n'
        '"%NORTHSTARCPP_PLAYER_EXE%" --scene "%~dp0official_benchmark.nscn" --shared-assets "%ROOT%\\engine\\northstarcpp\\resources\\sharedAssets" --explore %*\r\n'
        'exit /b %ERRORLEVEL%\r\n'
    ).encode("utf-8"))
    return {"startup_scene":cfg["startup_scene"],"camera_duration_s":round(duration,6),
            "scene_records":scene_count,"source_textures":tex_report["texture_count"],
            "source_mesh_instances":report["native_mesh_instances"],
            "authored_light_components":report["native_scene_light_components"]}
if __name__=="__main__":
    print(json.dumps(main(),indent=2))
