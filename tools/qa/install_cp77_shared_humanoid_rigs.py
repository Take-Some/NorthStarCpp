#!/usr/bin/env python3
"""Install source-verified Cyberpunk humanoid rig YMTs as reusable NorthStar shared assets.

This operation only copies assets already extracted locally by the user.
It never edits source RED4 data or claims mesh skinning/animation compatibility.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import SRC, DEST, RIGS, convert, decode

SHARED = ROOT / "engine/northstarcpp/resources/sharedAssets/characters/cp77/rigs"
CATALOG = SHARED.parent / "humanoid_rigs.json"


def install(*, apply: bool = False) -> dict:
    records = []
    for slug in RIGS:
        source = SRC / slug / (slug + ".rig.json")
        if not source.is_file():
            raise FileNotFoundError("Original RED4 rig source missing: " + str(source))
        expected, proof = convert(source, slug)
        project_file = DEST / (slug + ".ymt")
        if not project_file.is_file() or project_file.read_bytes() != expected:
            raise ValueError("Project YMT does not match verified RED4 source: " + str(project_file))
        joints = decode(expected).findall("./Skeleton/Joint")
        if len(joints) != 71:
            raise ValueError("Incorrect joint count for " + slug)
        for i, joint in enumerate(joints):
            if int(joint.attrib["index"]) != i:
                raise ValueError("Noncanonical joint index: " + slug)
        target = SHARED / (slug + ".ymt")
        if target.exists() and target.read_bytes() != expected:
            raise FileExistsError("Refusing to replace modified shared skeleton: " + str(target))
        if apply and not target.exists():
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(expected)
        installed = target.is_file() and target.read_bytes() == expected
        records.append({
            "id": slug,
            "source_format": "cyberpunk2077.animRig.aPoseLS",
            "source_sha256": proof["original_sha256"],
            "joint_count": len(joints),
            "rig_asset": "characters/cp77/rigs/" + slug + ".ymt",
            "project_asset": "assets/characters/cp77/rigs/" + slug + ".ymt",
            "native_sha256": hashlib.sha256(expected).hexdigest(),
            "verified_original_parent_indices": True,
            "verified_original_local_bind_pose": True,
            "mesh_skin_binding_verified": False,
            "gpu_skinning_verified": False,
            "installed_in_shared_assets": installed,
        })
    output = {
        "schema": "northstar.shared-humanoid-rig-library.v1",
        "purpose": "Humanoid skeleton templates for independently authored NPC appearances",
        "rigs": records,
        "ready_for_mesh_binding": False,
        "notes": [
            "Bone names and indices refer to the original RED4 humanoid rig; no fallback or inferred skin palette is implied.",
            "Skin binding must validate vertex palette IDs and inverse bind matrices per mesh.",
            "Motion clips must match the rig or use explicit retargeting.",
        ],
    }
    if apply:
        CATALOG.parent.mkdir(parents=True, exist_ok=True)
        CATALOG.write_text(json.dumps(output, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--apply", action="store_true", help="Install checked YMTs into sharedAssets")
    args = parser.parse_args()
    data = install(apply=args.apply)
    print(json.dumps({"installed": [x["id"] for x in data["rigs"] if x["installed_in_shared_assets"]],
                      "total": len(data["rigs"]), "catalog": str(CATALOG)}, ensure_ascii=True))
    if args.apply and not all(x["installed_in_shared_assets"] for x in data["rigs"]):
        raise SystemExit(1)
