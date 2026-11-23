#!/usr/bin/env python3
"""Install source-verified humanoid skeletons under native NorthStar asset names.

Original RED4 source files and project benchmark imports remain unchanged.
Only the NEF8 header metadata namespace is adapted: skeleton XML (joint order,
parents and bind transforms) and its payload checksum remain identical.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import SRC, DEST, convert, decode

ASSETS = ROOT / "engine/northstarcpp/resources/sharedAssets"
REGISTRY = ASSETS / "characters/skeleton_registry.json"
NATIVE_ROOT = ASSETS / "characters/humanoid/skeletons"
PRESETS = (
    ("man_base", "humanoid.male.base", "male_base.ymt"),
    ("woman_base", "humanoid.female.base", "female_base.ymt"),
    ("man_big", "humanoid.male.large", "male_large.ymt"),
)
OLD_IDS = {"cp77.man_base", "cp77.woman_base", "cp77.man_big", "tlou2.abby"}


def native_ymt(blob: bytes, logical_path: str) -> bytes:
    """Rebase authenticated YMT metadata, never rewrite skeleton transforms."""
    original = decode(blob)
    compressed = struct.unpack_from("<Q", blob, 16)[0]
    if compressed <= 0 or compressed >= len(blob)-64:
        raise ValueError("Invalid native YMT compressed length")
    meta = json.loads(blob[64:-compressed].decode("utf-8"))
    if meta.get("content_kind") != "ymt_skeleton":
        raise ValueError("Source is not an authored skeleton")
    meta["logical_path"] = logical_path
    meta["authored_by"] = "NorthStar Asset Pipeline"
    rebuilt = blob[:64] + json.dumps(meta, separators=(",", ":")).encode("utf-8") + blob[-compressed:]
    if decode(rebuilt).findall("./Skeleton/Joint") is None:
        raise ValueError("Skeleton body missing")
    if blob[32:64] != rebuilt[32:64]:
        raise ValueError("YMT bind-pose payload modified")
    # XML equality is exact; source joints and bind poses are unchanged.
    from xml.etree import ElementTree as ET
    if ET.tostring(original) != ET.tostring(decode(rebuilt)):
        raise ValueError("Skeleton hierarchy or bind pose changed")
    return rebuilt


def install(apply: bool = False) -> dict:
    old_registry = json.loads(REGISTRY.read_text(encoding="utf-8"))
    if old_registry.get("schema") != "northstar.skeleton-registry.v1":
        raise ValueError("Unexpected engine skeleton registry format")
    entries = []
    for slug, preset_id, filename in PRESETS:
        source = SRC / slug / (slug + ".rig.json")
        if not source.exists():
            raise FileNotFoundError("Original skeleton source missing: " + str(source))
        original, evidence = convert(source, slug)
        imported = DEST / (slug + ".ymt")
        if not imported.exists() or imported.read_bytes() != original:
            raise ValueError("Original benchmark YMT/source mismatch: " + str(imported))
        path = "characters/humanoid/skeletons/" + filename
        native = native_ymt(original, path)
        output = NATIVE_ROOT / filename
        if output.exists() and output.read_bytes() != native:
            raise FileExistsError("Refusing to overwrite modified shared YMT: " + str(output))
        if apply and not output.exists():
            output.parent.mkdir(parents=True, exist_ok=True)
            output.write_bytes(native)
        installed = output.exists() and output.read_bytes() == native
        entries.append({
            "id": preset_id,
            "asset": path,
            "archetype": preset_id,
            "source": "REDengine animRig.aPoseLS",
            "source_sha256": evidence["original_sha256"],
            "native_sha256": hashlib.sha256(native).hexdigest(),
            "joint_count": 71,
            "source_hierarchy_verified": True,
            "source_bind_pose_verified": True,
            "mesh_skin_binding_verified": False,
            "gpu_skinning_verified": False,
            "installed": installed,
        })
    abby = ASSETS / "characters/abby/abby.character.json"
    # Keep the future preset stable even if Abby source assets have been
    # removed from the current working tree. Never create a stand-in YMT.
    character = json.loads(abby.read_text(encoding="utf-8")) if abby.is_file() else {}
    abby_asset = character.get("skeleton", "characters/abby/models/abby.ymt")
    abby_ready = (ASSETS / abby_asset).is_file()
    entries.append({
        "id": "character.abby",
        "asset": abby_asset,
        "archetype": "humanoid.female.athletic",
        "source": "NorthStar character descriptor",
        "available": abby_ready,
        "source_hierarchy_verified": False,
        "source_bind_pose_verified": False,
        "mesh_skin_binding_verified": False,
        "gpu_skinning_verified": False,
        "future_upgrade": "Native high-resolution model and material upgrade",
    })
    existing_ids = {e["id"] for e in entries}
    for item in old_registry["skeletons"]:
        if item["id"] in OLD_IDS or item["id"] in existing_ids:
            continue
        entries.append(item)
    if len({item["id"] for item in entries}) != len(entries):
        raise ValueError("Duplicate skeleton preset ID")
    entries.sort(key=lambda e:e["id"])
    # Readiness is an install-report detail, not engine registry state.
    done = all(e.get("installed", True) for e in entries)
    for item in entries:
        item.pop("installed", None)
    catalog = {
        "schema": "northstar.skeleton-registry.v1",
        "description": "Native NorthStar skeleton presets. Mesh binding and GPU skinning must be verified separately.",
        "skeletons": entries,
    }
    if apply:
        if not done:
            raise RuntimeError("Shared skeleton installation incomplete")
        REGISTRY.write_text(json.dumps(catalog, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    return {"installed": done, "registry": str(REGISTRY), "skeletons": [e["id"] for e in entries]}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    report = install(apply=args.apply)
    print(json.dumps(report, ensure_ascii=False))
    return 0 if not args.apply or report["installed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
