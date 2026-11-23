#!/usr/bin/env python3
"""Reproducible D3D12 CP77 layered upload A/B, without changing scene fidelity.

The legacy run reenables all-byte fingerprinting, source byte cloning and
blocking waits for newly queued layer uploads. It is a controlled comparison
inside the current renderer binary, not a historical binary regression.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
PROJECT = ROOT.parent / "Projects" / "CyberpunkRendererBenchmark"
SCENE = PROJECT / "official_benchmark.nscn"
SHARED = ROOT / "engine" / "northstarcpp" / "resources" / "sharedAssets"
DEFAULT_PLAYER = ROOT / "out" / "qa" / "cp77-build" / "northstarcpp_player.exe"

OVERRIDE_FLAGS = (
    "NORTHSTARCPP_QA_SYNC_LAYERED_UPLOAD",
    "NORTHSTARCPP_QA_FULL_LAYER_HASH",
    "NORTHSTARCPP_QA_COPY_LAYER_SOURCE",
    "NORTHSTARCPP_QA_RENDER_BREAKDOWN",
    "NORTHSTARCPP_QA_LAYER_UPLOAD_CPU",
    "NORTHSTARCPP_TRACE_MULTILAYER_GPU",
    "NORTHSTARCPP_ENABLE_LAYER_STAGING_POOL",
    "NORTHSTARCPP_QA_DISABLE_LAYER_STAGING_REUSE",
    "NORTHSTARCPP_DISABLE_RIGID_GPU",
    "NORTHSTARCPP_DISABLE_RIGID_INSTANCE_REUSE",
    "NORTHSTARCPP_DISABLE_RIGID_FRAME_REUSE",
    "NORTHSTARCPP_DISABLE_LAYERED_FRAME_REUSE",
)
LEGACY_FLAGS = (
    "NORTHSTARCPP_QA_SYNC_LAYERED_UPLOAD",
    "NORTHSTARCPP_QA_FULL_LAYER_HASH",
    "NORTHSTARCPP_QA_COPY_LAYER_SOURCE",
)


def summarize(report: dict) -> dict:
    fps = report["fps"]
    metrics = report["metrics"]
    return {
        "average_fps": fps["average"],
        "low_1pct_fps": fps["low_1pct"],
        "frame_cpu_p50_ms": metrics["frame_cpu_wall"]["p50"],
        "frame_cpu_p95_ms": metrics["frame_cpu_wall"]["p95"],
        "frame_cpu_p99_ms": metrics["frame_cpu_wall"]["p99"],
        "frame_cpu_max_ms": metrics["frame_cpu_wall"]["max"],
        "render_p99_ms": metrics["rendering"]["p99"],
        "gpu_p50_ms": metrics["gpu_frame"]["p50"],
        "gpu_p99_ms": metrics["gpu_frame"]["p99"],
    }


def run(player: Path, out: Path, mode: str,
        warmup: int, frames: int, timeout: int) -> dict:
    env = os.environ.copy()
    for flag in OVERRIDE_FLAGS:
        env.pop(flag, None)
    env.update({
        "NORTHSTARCPP_RENDER_PROVIDER": "d3d12",
        "NORTHSTARCPP_RENDER_VSYNC": "0",
        "NORTHSTARCPP_ENABLE_RIGID_DRAW_INSTANCING": "1",
        "NORTHSTARCPP_RIGID_STATIC_TEXTURES": "1",
        "NORTHSTARCPP_PROFILE_FRAMES": str(frames),
        "NORTHSTARCPP_PROFILE_AUTOSTOP": "1",
        "NORTHSTARCPP_PROFILE_ALLOW_SHORT": "1",
        "NORTHSTARCPP_PROFILE_WARMUP_FRAMES": str(warmup),
        "NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS": "1",
        "NORTHSTARCPP_PROFILE_REPORT_PATH": str(out / f"{mode}.json"),
    })
    if mode == "legacy":
        env.update({flag: "1" for flag in LEGACY_FLAGS})
    if mode not in ("legacy", "optimized"):
        raise ValueError("Unexpected benchmark mode")
    cmd = [str(player), "--explore", "--scene", str(SCENE),
           "--shared-assets", str(SHARED)]
    start = time.monotonic()
    proc = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True,
                          encoding="utf-8", errors="replace",
                          text=True, timeout=timeout, check=False)
    (out / f"{mode}.stderr.log").write_text(
        proc.stderr, encoding="utf-8")
    (out / f"{mode}.stdout.log").write_text(
        proc.stdout, encoding="utf-8")
    path = out / f"{mode}.json"
    if proc.returncode != 0 or not path.is_file():
        raise RuntimeError(
            f"{mode} returned {proc.returncode}; inspect {out / (mode + '.stderr.log')}")
    report = json.loads(path.read_text(encoding="utf-8"))
    errors = [line for line in proc.stderr.splitlines()
              if "[ERROR]" in line]
    if errors:
        raise RuntimeError(
            f"{mode} reported engine errors: {errors[:3]}")
    result = summarize(report)
    result.update({
        "elapsed_wall_seconds": round(time.monotonic()-start, 3),
        "exit_code": proc.returncode,
        "capture_report": path.name,
    })
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--player", type=Path, default=DEFAULT_PLAYER)
    parser.add_argument("--warmup-frames", type=int, default=240)
    parser.add_argument("--frames", type=int, default=240)
    parser.add_argument("--timeout", type=int, default=140)
    parser.add_argument("--mode", choices=("ab", "legacy", "optimized"),
                        default="ab")
    parser.add_argument("--output", type=Path,
                        default=ROOT / "out" / "qa" / "cp77_opt_round3" / "replay")
    args = parser.parse_args()
    if args.warmup_frames < 0 or args.frames < 10 or args.timeout < 1:
        parser.error("Invalid frame or timeout bounds")
    player = args.player.resolve()
    if not player.is_file() or not SCENE.is_file():
        parser.error("Expected Player binary and original scene")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    original = hashlib.sha256(SCENE.read_bytes()).hexdigest()
    modes = ("legacy", "optimized") if args.mode == "ab" else (args.mode,)
    result = {
        "schema": "northstar.qa.cp77.layered_upload.v1",
        "scene_sha256": original,
        "player": str(player),
        "renderer": "d3d12",
        "warmup_frames": args.warmup_frames,
        "capture_frames": args.frames,
        "note": ("All original scene assets and layers retained. Legacy is "
                 "an A/B flag in this binary, not the historical implementation."),
        "cases": {},
    }
    for mode in modes:
        result["cases"][mode] = run(
            player, out, mode, args.warmup_frames, args.frames,
            args.timeout)
        if hashlib.sha256(SCENE.read_bytes()).hexdigest() != original:
            raise RuntimeError("Benchmark scene changed between A/B samples")
        print(mode, json.dumps(result["cases"][mode], ensure_ascii=False))
    if len(modes) == 2:
        old, new = (result["cases"][name] for name in modes)
        result["comparison_pct"] = {
            "average_fps": round(100*(new["average_fps"]/old["average_fps"]-1), 2),
            "low_1pct_fps": round(100*(new["low_1pct_fps"]/old["low_1pct_fps"]-1), 2),
            "cpu_p99_reduction": round(
                100*(1-new["frame_cpu_p99_ms"]/old["frame_cpu_p99_ms"]), 2),
        }
    file = out / "report.json"
    file.write_text(json.dumps(result, indent=2, ensure_ascii=False)+"\n",
                    encoding="utf-8")
    print("saved", file)
    return 0


if __name__ == "__main__":
    sys.exit(main())
