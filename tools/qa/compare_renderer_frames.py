#!/usr/bin/env python3
"""Compare original and candidate Player builds on one scene and GPU."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PASSES = ("gpu_frame", "gpu_opaque", "gpu_deferred", "gpu_postfx", "gpu_hud")
CPP_FRAME_METRICS = ("raw_frame_interval", "frame_cpu_wall", "rendering")
PROFILE_PREFIX = "NORTHSTARCPP_PROFILE_"


def digest(path: Path) -> str:
    hash_ = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            hash_.update(chunk)
    return hash_.hexdigest()


def collect(args: argparse.Namespace, player: Path, provider: str, name: str,
            *, disable_rigid: bool = False) -> dict:
    report = args.output / f"{name}.json"
    log = args.output / f"{name}.log"
    if report.exists() or log.exists():
        raise RuntimeError(f"Use a new output directory. Existing capture at {name}")
    env = {
        key: value for key, value in os.environ.items()
        if not key.startswith(PROFILE_PREFIX)
    }
    env.update({
        "NORTHSTARCPP_RENDER_PROVIDER": provider,
        "NORTHSTARCPP_RENDER_VSYNC": "0",
        "NORTHSTARCPP_DISABLE_RIGID_GPU": "1" if disable_rigid else "0",
        "NORTHSTARCPP_PROFILE_FRAMES": str(args.frames),
        "NORTHSTARCPP_PROFILE_WARMUP_FRAMES": str(args.warmup),
        "NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS": "1",
        "NORTHSTARCPP_PROFILE_AUTOSTOP": "1",
        "NORTHSTARCPP_PROFILE_PARTIAL": "1",
        "NORTHSTARCPP_PROFILE_ALLOW_SHORT": "1",
        "NORTHSTARCPP_PROFILE_REPORT_PATH": str(report),
    })
    with log.open("wb") as output:
        run = subprocess.run(
            [str(player), "--explore", "--no-startup-logos", "--scene", str(args.scene),
             "--shared-assets", str(args.shared_assets)],
            cwd=ROOT, env=env, stdout=output, stderr=subprocess.STDOUT,
            timeout=args.timeout, check=False,
        )
    if run.returncode or not report.is_file():
        raise RuntimeError(f"{name} exited with {run.returncode}. See {log}")
    log_text = log.read_text(encoding="utf-8", errors="replace")
    if re.search(r"(?:renderer|d3d12|vulkan).{0,60}(?:fallback|falling back).*d3d11",
                 log_text, flags=re.IGNORECASE):
        raise RuntimeError(f"{name} switched render provider. See {log}")
    selected = re.findall(r"\[engine\.render\.qa\].*?selected=([a-z0-9]+).*?warp=(true|false)",
                          log_text)
    if not selected or any(item != (provider, "false") for item in selected):
        raise RuntimeError(f"{name} did not confirm the requested hardware provider. See {log}")
    data = json.loads(report.read_text(encoding="utf-8"))
    sample_count = data["gpu_samples"]
    if data["frames"] != args.frames or sample_count * 100 < 95 * args.frames:
        raise RuntimeError(
            f"{name} has {data['frames']} frames and {sample_count} valid GPU times. See {report}"
        )
    return {
        "frames": data["frames"],
        "gpu_samples": sample_count,
        "rigid_disabled": disable_rigid,
        "metrics": {key: data["metrics"][key] for key in (*CPP_FRAME_METRICS, *PASSES)
                    if key in data["metrics"]},
        "fps": data["fps"],
        "report": report.name,
        "log": log.name,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True, help="Original Player executable")
    parser.add_argument("--candidate", type=Path, required=True, help="Candidate Player executable")
    parser.add_argument("--scene", type=Path, required=True)
    parser.add_argument("--shared-assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--renderer", choices=("all", "vulkan", "d3d12"), default="all")
    parser.add_argument("--rigid-control", action="store_true",
                        help="Also measure Vulkan candidate with rigid instancing disabled")
    parser.add_argument("--frames", type=int, default=1000)
    parser.add_argument("--warmup", type=int, default=120)
    parser.add_argument("--timeout", type=int, default=900, help="Seconds per run")
    args = parser.parse_args()
    if args.frames < 100 or args.warmup < 0 or args.timeout < 1:
        parser.error("Require at least 100 frames, nonnegative warmup and positive timeout")
    for attr in ("baseline", "candidate", "scene", "shared_assets", "output"):
        setattr(args, attr, getattr(args, attr).resolve())
    for path in (args.baseline, args.candidate, args.scene):
        if not path.is_file():
            parser.error(f"Missing input file {path}")
    if not args.shared_assets.is_dir():
        parser.error(f"Missing shared assets directory {args.shared_assets}")

    args.output.mkdir(parents=True, exist_ok=True)
    summary_path = args.output / "summary.json"
    if summary_path.exists():
        parser.error(f"Report already exists at {summary_path}")
    players = {"baseline": args.baseline, "candidate": args.candidate}
    renderers = ("vulkan", "d3d12") if args.renderer == "all" else (args.renderer,)
    scene_hash = digest(args.scene)
    comparisons = {}
    summary = {
        "schema": "northstar.renderer.ab.v1",
        "scene": str(args.scene),
        "scene_sha256": scene_hash,
        "shared_assets": str(args.shared_assets),
        "warmup": args.warmup,
        "players": {key: {"path": str(path), "sha256": digest(path)}
                    for key, path in players.items()},
        "comparisons": comparisons,
    }
    for index, renderer in enumerate(renderers):
        cases = {}
        captures = [(name, player, False) for name, player in players.items()]
        if index % 2:
            captures.reverse()
        if args.rigid_control and renderer == "vulkan":
            captures.append(("candidate_rigid_disabled", args.candidate, True))
        for variant, player, disable_rigid in captures:
            plugin = player.with_name(f"render_{renderer}.dll")
            plugin_hash = digest(plugin)
            cases[variant] = collect(args, player, renderer, f"{renderer}-{variant}",
                                     disable_rigid=disable_rigid)
            if digest(args.scene) != scene_hash or digest(plugin) != plugin_hash:
                raise RuntimeError("The scene or provider binary changed during capture")
            cases[variant]["provider_sha256"] = plugin_hash
            print(renderer, variant, cases[variant]["metrics"]["gpu_frame"], flush=True)
        delta = {}
        for metric, original in cases["baseline"]["metrics"].items():
            current = cases["candidate"]["metrics"].get(metric)
            if current:
                delta[metric] = {p: round(current[p]-original[p], 5) for p in ("p50", "p95", "p99")}
        comparisons[renderer] = {**cases, "candidate_minus_baseline_ms": delta}
        summary_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(summary_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
