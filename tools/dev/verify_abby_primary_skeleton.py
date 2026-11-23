#!/usr/bin/env python3
"""Verify imported Abby YMT against the local native joint hierarchy.

Checks every bone name/parent and every SOURCE-AUTHORED primary bind Q/T/S.
Quaternions q and -q describe the same orientation. Reconstructed helper
joint binds are deliberately NOT classified as native verified.
The report stays under private out/; no source details enter the game assets.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import struct
import sys
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.native_pak import NaughtyDogPak

PAK = Path(
    r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\archives"
    r"\sp-common\actor97\abby-skel.pak"
)
YMT = (
    ROOT / "engine/northstarcpp/resources/sharedAssets/characters/abby"
    / "models/abby.ymt"
)
REPORT = (
    ROOT / "out/tlou2_native/abby_original/abby_primary_skeleton_parity.json"
)


def verify(source: Path = PAK, ymt: Path = YMT, output: Path = REPORT):
    pak = NaughtyDogPak(source)
    original = pak.skeleton()
    raw = ymt.read_bytes()
    if raw[:4] != b"NEF8":
        raise ValueError("Invalid YMT header")
    size = struct.unpack_from("<Q", raw, 16)[0]
    document = ET.fromstring(zlib.decompress(raw[-size:], wbits=-15))
    bones = list(document.iter("Joint"))
    names = original["names"]
    parents = original["parents"]
    if len(bones) != len(names):
        raise ValueError("Imported rig bone count differs from source")
    failed = []
    max_position_error = 0.0
    max_rotation_error = 0.0
    max_scale_error = 0.0
    opposite_quaternion_signs = 0
    primary = 0
    for i, node in enumerate(bones):
        if (node.get("name") != names[i] or
                int(node.get("parent_index", "-999")) != parents[i]):
            failed.append({"bone": i, "reason": "hierarchy mismatch"})
            continue
        root = i
        while parents[root] >= 0:
            root = parents[root]
        if root != 0:
            continue
        primary += 1
        t, q, scale = original["bind"][i]
        observed = tuple(float(node.get(x)) for x in (
            "tx", "ty", "tz", "qx", "qy", "qz", "qw", "sx", "sy", "sz"
        ))
        if any(not math.isfinite(x) for x in observed):
            failed.append({"bone": i, "reason": "nonfinite bind"})
            continue
        position_error = max(abs(a-b) for a,b in zip(t, observed[:3]))
        direct_error = max(abs(a-b) for a,b in zip(q, observed[3:7]))
        inverse_error = max(abs(a+b) for a,b in zip(q, observed[3:7]))
        if inverse_error < direct_error:
            opposite_quaternion_signs += 1
        rotation_error = min(direct_error, inverse_error)
        scale_error = max(abs(a-b) for a,b in zip(scale, observed[7:]))
        max_position_error = max(max_position_error, position_error)
        max_rotation_error = max(max_rotation_error, rotation_error)
        max_scale_error = max(max_scale_error, scale_error)
        if max(position_error, rotation_error, scale_error) > 3e-6:
            failed.append({"bone": i, "reason": "authored bind mismatch",
                           "position": position_error,
                           "rotation": rotation_error,
                           "scale": scale_error})
    passed = not failed and primary == original["authored_transform_count"]
    result = {
        "schema": "northstar.import.private_primary_skeleton_verification.v1",
        "verified": passed,
        "source_pak_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
        "ymt_sha256": hashlib.sha256(raw).hexdigest(),
        "all_bone_names_and_parents_match": not any(
            e["reason"] == "hierarchy mismatch" for e in failed
        ),
        "joints": len(names),
        "source_authored_primary_joints": primary,
        "equivalent_opposite_sign_quaternions": opposite_quaternion_signs,
        "maximum_component_position_error": max_position_error,
        "maximum_component_rotation_error_up_to_sign": max_rotation_error,
        "maximum_component_scale_error": max_scale_error,
        "reconstructed_helper_joint_binds_source_verified": False,
        "ice_animated_joint_tracks_source_verified": False,
        "errors": failed[:100],
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf8",
    )
    print("ABBY_SKELETON", json.dumps({
        "verified": passed,
        "joints": len(names),
        "source_primary": primary,
        "equivalent_quat_signs": opposite_quaternion_signs,
        "max_position_error": max_position_error,
        "max_rotation_error": max_rotation_error,
        "max_scale_error": max_scale_error,
        "errors": len(failed),
    }))
    if not passed:
        raise SystemExit(2)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=PAK)
    parser.add_argument("--ymt", type=Path, default=YMT)
    parser.add_argument("--report", type=Path, default=REPORT)
    args = parser.parse_args()
    verify(args.source, args.ymt, args.report)
