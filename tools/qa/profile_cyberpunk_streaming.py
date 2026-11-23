"""Bounded full-frame GPU streaming acceptance on the existing Cyberpunk map.

Run from repository root:
    python tools/qa/profile_cyberpunk_streaming.py --scene benchmark_elcoyote --frames 120
    python tools/qa/profile_cyberpunk_streaming.py --scene official_benchmark --frames 120

Reports and stdout/stderr live under out/qa/cyberpunk_streaming.
No source-game files or user-authored scenes are modified.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
PROJECT = ROOT.parent / "Projects" / "CyberpunkRendererBenchmark"
PLAYER = Path(os.environ.get("NORTHSTARCPP_QA_PLAYER_BINARY",
    str(ROOT / "out" / "build" / "northstarcpp_player.exe")))
SHARED = ROOT / "engine" / "northstarcpp" / "resources" / "sharedAssets"
OUT = ROOT / "out" / "qa" / "cyberpunk_streaming"


def run(scene: str, backend: str, frames: int, timeout: int,
        warmup_frames: int | None = None) -> dict:
    if scene not in {"benchmark_elcoyote", "official_benchmark"}:
        raise ValueError("Unsupported Cyberpunk scene")
    if backend not in {"vulkan", "d3d12"}:
        raise ValueError("Unsupported render backend")
    if not 60 <= frames <= 1000000:
        raise ValueError("Short QA requires 60-1000000 frames")
    if warmup_frames is not None and not 0 <= warmup_frames <= 10000:
        raise ValueError("Warmup must be between 0 and 10000 frames")
    scene_path = PROJECT / (scene + ".nscn")
    for file in (scene_path, PLAYER, SHARED):
        if not file.exists():
            raise FileNotFoundError(file)
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "logs").mkdir(exist_ok=True)
    label = f"{scene}_{backend}_{frames}"
    if warmup_frames is not None:
        label += f"_warm{warmup_frames}"
    profile_path = OUT / (label + ".frame_profile.json")
    profile_path.unlink(missing_ok=True)
    env = os.environ.copy()
    env.update({
        "NORTHSTARCPP_RENDER_PROVIDER": backend,
        "NORTHSTARCPP_PHYSICS_PROVIDER": "jolt",
        "NORTHSTARCPP_PROFILE_FRAMES": str(frames),
        "NORTHSTARCPP_PROFILE_ALLOW_SHORT": "1",
        "NORTHSTARCPP_PROFILE_AUTOSTOP": "1",
        "NORTHSTARCPP_PROFILE_PARTIAL": "1",
        "NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS": "1",
        "NORTHSTARCPP_LOG_DIRECTORY": str(OUT / "logs"),
        "NORTHSTARCPP_PROFILE_REPORT_PATH": str(profile_path),
    })
    if warmup_frames is not None:
        env["NORTHSTARCPP_PROFILE_WARMUP_FRAMES"] = str(warmup_frames)
    command = [
        str(PLAYER), "--explore", "--scene", str(scene_path),
        "--shared-assets", str(SHARED),
    ]
    start = time.perf_counter()
    expired = False
    try:
        child = subprocess.run(
            command, cwd=PLAYER.parent, env=env, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, encoding="utf-8", errors="replace",
            timeout=timeout,
        )
        stdout, stderr, exit_code = child.stdout, child.stderr, child.returncode
    except subprocess.TimeoutExpired as ex:
        expired = True
        stdout = ex.stdout.decode("utf-8", "replace") if isinstance(ex.stdout, bytes) else ex.stdout or ""
        stderr = ex.stderr.decode("utf-8", "replace") if isinstance(ex.stderr, bytes) else ex.stderr or ""
        exit_code = 124
    (OUT / (label + ".stdout.log")).write_text(stdout, encoding="utf-8")
    (OUT / (label + ".stderr.log")).write_text(stderr, encoding="utf-8")
    profile = None
    if profile_path.exists():
        try:
            profile = json.loads(profile_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError:
            pass
    if profile is None:
        for line in reversed(stderr.splitlines()):
            if '"event":"northstarcpp.frame_profile"' in line:
                try:
                    profile = json.loads(line[line.index("{"):])
                    break
                except (ValueError, IndexError):
                    pass
    result = {
        "scene": scene, "backend": backend, "frames_requested": frames,
        "warmup_frames": int(env.get("NORTHSTARCPP_PROFILE_WARMUP_FRAMES", "0")),
        "scene_sha256": hashlib.sha256(scene_path.read_bytes()).hexdigest(),
        "frames_observed": profile.get("frames") if profile else None,
        "elapsed_seconds": round(time.perf_counter() - start, 3),
        "exit_code": exit_code, "timed_out": expired,
        "pass": exit_code == 0 and not expired and profile is not None
                and profile.get("frames") == frames,
        "profile": profile,
        "errors": [line for line in stderr.splitlines()
                   if "[ERROR]" in line or "FAIL" in line][-12:],
    }
    (OUT / (label + ".summary.json")).write_text(
        json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8"
    )
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", choices=["benchmark_elcoyote", "official_benchmark"],
                        default="benchmark_elcoyote")
    parser.add_argument("--backend", choices=["vulkan", "d3d12"], default="vulkan")
    parser.add_argument("--frames", type=int, default=120)
    parser.add_argument("--timeout", type=int, default=100)
    parser.add_argument("--warmup-frames", type=int, default=None,
                        help="Exclude this many initial frames from capture")
    args = parser.parse_args()
    result = run(args.scene, args.backend, args.frames, args.timeout,
                 warmup_frames=args.warmup_frames)
    metrics = result.get("profile") or {}
    print(json.dumps({
        "pass": result["pass"], "exit_code": result["exit_code"],
        "timed_out": result["timed_out"],
        "scene": result["scene"], "frames_observed": result["frames_observed"],
        "warmup_frames": result["warmup_frames"],
        "scene_sha256": result["scene_sha256"],
        "elapsed_seconds": result["elapsed_seconds"],
        "fps": metrics.get("fps"),
        "frame_times": {
            key: value for key, value in metrics.get("metrics", {}).items()
            if key in {"raw_frame_interval", "scene_streaming", "asset_streaming",
                       "frame_cpu_wall", "gpu_frame"}
        },
        "streaming_qos": metrics.get("qos"),
        "errors": result["errors"],
    }, ensure_ascii=False))
    return 0 if result["pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
