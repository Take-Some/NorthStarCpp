#!/usr/bin/env python3
"""Non-destructive NorthStar Player stability replay with immutable QA evidence.

Uses the real KaylaNightCity scene and the existing timecycle frame collector.
A short run is a diagnostic slice, NOT a 1,000-frame production acceptance.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import sys

import profile_timecycle_nightcity as qa


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", choices=("d3d12", "vulkan"), default="d3d12")
    parser.add_argument("--frames", type=int, default=120)
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()
    if not 100 <= args.frames <= 10000 or not 30 <= args.timeout <= 600:
        parser.error("frames must be 100..10000 and timeout 30..600")
    root = Path(__file__).resolve().parents[2]
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    qa.OUTPUT = root / "out" / "qa" / ("kaylanightcity-p0-" + stamp)
    if args.frames < 1000:
        os.environ["NORTHSTARCPP_PROFILE_ALLOW_SHORT"] = "1"
    data = qa.run(args.backend, frames=args.frames, timeout=args.timeout)
    profile = data.get("profile") or {}
    summary = {
        "backend": args.backend,
        "requested_frames": args.frames,
        "captured_frames": profile.get("frames", 0),
        "exit_code": data.get("exit_code"),
        "timed_out": data.get("timed_out"),
        "pass": data.get("pass"),
        "diagnostic_only": args.frames < 1000,
        "error_count": len(data.get("errors") or []),
        "frame_cpu_p50_ms": profile.get("metrics", {}).get("frame_cpu_wall", {}).get("p50"),
        "gpu_p50_ms": profile.get("metrics", {}).get("gpu_frame", {}).get("p50"),
        "evidence_directory": str(qa.OUTPUT),
    }
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    return 0 if data["pass"] else 1


if __name__ == "__main__":
    sys.exit(main())
