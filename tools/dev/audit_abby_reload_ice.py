#!/usr/bin/env python3
"""Fail-closed structural audit of locally extracted Abby reload ICE buffers.

No decompression, TRS reconstruction, skeleton mapping or YCD conversion is
claimed. Outputs metadata only; does not expose copyrighted source bytes.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

MAGIC = bytes.fromhex("02014341")
DEFAULT = Path(__file__).resolve().parents[2] / "out/build/private_tlou2/abby_pistol_reload_ice"


def inspect(path: Path, expected: dict) -> dict:
    data = path.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if len(data) < 64 or data[:4] != MAGIC:
        raise ValueError(f"{path.name}: invalid ICE signature/short header")
    if len(data) != expected["bytes"] or digest != expected["sha256"]:
        raise ValueError(f"{path.name}: manifest size/hash mismatch")
    declared_bytes = struct.unpack_from("<I", data, 8)[0]
    if declared_bytes != len(data):
        raise ValueError(f"{path.name}: ICE internal size mismatch")
    kind, count = struct.unpack_from("<HH", data, 12)
    if kind not in (1, 6) or not 0 < count < 10000:
        raise ValueError(f"{path.name}: unrecognized ICE header fields")
    step = struct.unpack_from("<f", data, 44)[0]
    if not 0 < step < 1:
        raise ValueError(f"{path.name}: invalid candidate time step")
    return {
        "name": expected["name"], "bytes": len(data), "sha256": digest,
        "header_kind_unverified": kind, "header_count_unverified": count,
        "header_step_seconds_unverified": step,
        "status": "compressed_ICE_verified_not_decoded",
    }


def verify_pak_links(folder: Path, clips: list[dict], pak_path: Path) -> list[dict]:
    """Resolve original ANIM -> ICE / ANIM_RAWCHANNELS pointers without decoding channels."""
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from native_pak import NaughtyDogPak

    package = NaughtyDogPak(pak_path)
    records = {record["name"]: record for record in package.typed("ANIM")}
    verified = []
    for entry in clips:
        name = entry["name"]
        if name not in records:
            raise ValueError(f"Source ANIM entry missing: {name}")
        anim_offset = records[name]["offset"]
        ice_offset = package.pointer(anim_offset + 56)
        channels_offset = package.pointer(anim_offset + 64)
        if ice_offset != entry["source_ice_offset"] or channels_offset != entry["source_rawchannels_offset"]:
            raise ValueError(f"Source PAK pointer mismatch: {name}")
        original = (folder / entry["file"]).read_bytes()
        if package.data[ice_offset:ice_offset+len(original)] != original:
            raise ValueError(f"Source ICE payload differs from original PAK: {name}")
        if not 0 <= channels_offset <= len(package.data) - 24:
            raise ValueError(f"Raw channel record out of PAK bounds: {name}")
        channel_set_count = struct.unpack_from("<I", package.data, channels_offset)[0]
        if not 1 <= channel_set_count <= 64:
            raise ValueError(f"Raw channel set count implausible: {name}")
        data_begin = package.pointer(channels_offset + 8)
        if not 0 <= data_begin < len(package.data):
            raise ValueError(f"Raw channel data pointer out of PAK bounds: {name}")
        verified.append({
            "name": name,
            "original_anim_offset": anim_offset,
            "source_ice_offset": ice_offset,
            "source_rawchannels_offset": channels_offset,
            "raw_channel_set_count_unverified": channel_set_count,
            "raw_channel_data_offset": data_begin,
            "mapping_status": "source_pointers_verified_channel_layout_not_decoded",
        })
    return verified


def inspect_ymt_rig(path: Path) -> dict:
    """Validate imported rig structure; does not infer ICE channel-to-bone mapping."""
    import math
    import sys
    import xml.etree.ElementTree as ET
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from native_decoded_tracks_to_ycd import unpack_nef8

    root = ET.fromstring(unpack_nef8(path))
    joints = root.findall("./Skeleton/Joint")
    if not joints:
        raise ValueError("Missing imported YMT skeleton")
    index = {}
    for i, joint in enumerate(joints):
        if int(joint.attrib["index"]) != i:
            raise ValueError("Noncontiguous YMT joint indices")
        name = joint.attrib["name"]
        if name in index:
            raise ValueError("Duplicate YMT bone name")
        parent = int(joint.attrib["parent_index"])
        if parent >= i or parent < -1:
            raise ValueError("Invalid YMT joint parent hierarchy")
        q = [float(joint.attrib[k]) for k in ("qx", "qy", "qz", "qw")]
        xyz = [float(joint.attrib[k]) for k in ("tx", "ty", "tz", "sx", "sy", "sz")]
        if not all(math.isfinite(x) for x in q + xyz):
            raise ValueError("Nonfinite joint bind transform")
        if abs(sum(x*x for x in q)-1) > .05 or min(xyz[3:]) <= 0:
            raise ValueError("Invalid joint bind orientation or scale")
        index[name] = i
    required = ("root", "l_elbow", "r_elbow", "l_wrist", "r_wrist",
                "l_hand_prop_attachment", "r_hand_prop_attachment")
    missing = [name for name in required if name not in index]
    if missing:
        raise ValueError("Missing required Abby arm and weapon sockets: " + str(missing))
    return {
        "skeleton_sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "joint_count": len(joints),
        "required_joint_indices": {name:index[name] for name in required},
        "joint_bind_hierarchy_validated": True,
        "ice_channel_joint_mapping_verified": False,
    }


def audit(folder: Path, pak_path: Path | None = None, ymt_path: Path | None = None) -> dict:
    manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
    if manifest.get("schema") != "northstar.tlou2r.abby_pistol_reload_ice.v1":
        raise ValueError("Unexpected source manifest schema")
    clips = manifest["clips"]
    names = [v["name"] for v in clips]
    if len(names) != len(set(names)):
        raise ValueError("Duplicate source clip names")
    results = []
    for entry in clips:
        filename = entry["file"]
        if Path(filename).name != filename or not filename.endswith(".iceanim"):
            raise ValueError("Unsafe filename")
        results.append(inspect(folder / filename, entry))
    groups = {}
    for result in results:
        name = result["name"]
        if name.endswith(("-part", "-add", "-gun")):
            group, role = name.rsplit("-", 1)
            groups.setdefault(group, []).append(role)
    for name, roles in groups.items():
        if sorted(roles) != ["add", "gun", "part"]:
            raise ValueError(f"Incomplete coordinated reload source group: {name}")
    links = verify_pak_links(folder, clips, pak_path) if pak_path else []
    return {
        "schema": "northstar.ice.reload.audit.v1",
        "source_pak_links": links,
        "source_pak_links_verified": len(links),
        "rig": inspect_ymt_rig(ymt_path) if ymt_path else None,
        "source_count": len(results),
        "coordinated_groups": sorted(groups),
        "validated_sources": results,
        "decoded_joint_tracks": 0,
        "compiled_ycd": 0,
        "playback_accepted": False,
        "note": "Header field interpretations are tentative; no decoded transforms or fabricated animation.",
    }


def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--input", type=Path, default=DEFAULT)
    p.add_argument("--report", type=Path)
    p.add_argument("--pak", type=Path, help="Original extracted local ANIM PAK for pointer checks")
    p.add_argument("--ymt", type=Path, help="NorthStar imported Abby skeleton")
    a = p.parse_args()
    report = audit(a.input, a.pak, a.ymt)
    output = json.dumps(report, indent=2, ensure_ascii=False)
    if a.report:
        a.report.parent.mkdir(parents=True, exist_ok=True)
        a.report.write_text(output + "\n", encoding="utf-8")
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
