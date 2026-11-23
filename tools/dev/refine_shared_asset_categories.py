#!/usr/bin/env python3
"""Semantic layout pass for low-risk shared NorthStar runtime assets.

Only moves specifically audited files with explicit reference rewrites.
Duplicate material is archived, not destroyed. All existing data is verified.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil

REPO = Path(__file__).resolve().parents[2]
ASSETS = REPO / "engine/northstarcpp/resources/sharedAssets"
ARCHIVE = REPO / ".northstarcpp/backups/sharedAssets-layout-20261119"

MOVES = (
    ("animations/abby_locomotion.nagraph.xml",
     "characters/abby/animations/abby_locomotion.nagraph.xml"),
    ("cinematics/northstar_intro.camera-cutscene.json",
     "cinematics/intro/northstar_intro.camera-cutscene.json"),
    ("collisions/prop_barier_conc_01a.ybn",
     "collisions/props/prop_barier_conc_01a.ybn"),
)
REFS = {
    "tests/animation_graph_smoke.cpp": [
        ("animations/abby_locomotion.nagraph.xml",
         "characters/abby/animations/abby_locomotion.nagraph.xml"),
    ],
    "tests/viewport_skeletal_pipeline_smoke.cpp": [
        ("animations/abby_locomotion.nagraph.xml",
         "characters/abby/animations/abby_locomotion.nagraph.xml"),
    ],
    "engine/northstarcpp/CMakeLists.txt": [
        ("cinematics/northstar_intro.camera-cutscene.json",
         "cinematics/intro/northstar_intro.camera-cutscene.json"),
    ],
}
DUPLICATE = ASSETS / "models/weapon/weapon_shell.ymat"
CANONICAL = ASSETS / "materials/weapon/shell.ymat"
DUPLICATE_ARCHIVE = ARCHIVE / "duplicates/models/weapon/weapon_shell.ymat"


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def preflight() -> dict:
    for old, new in MOVES:
        if not (ASSETS/old).is_file() or (ASSETS/new).exists():
            raise RuntimeError(f"Source missing or destination occupied: {old} -> {new}")
    if not DUPLICATE.is_file() or not CANONICAL.is_file():
        raise RuntimeError("Material duplicate or canonical asset missing")
    if sha(DUPLICATE) != sha(CANONICAL) or DUPLICATE_ARCHIVE.exists():
        raise RuntimeError("Material is not byte-identical or archive occupied")
    changed = {}
    for rel, pairs in REFS.items():
        path = REPO / rel
        content = path.read_bytes()
        result = content
        for old, new in pairs:
            if old.encode("utf8") not in result:
                raise RuntimeError(f"Expected reference absent: {rel}: {old}")
            result = result.replace(old.encode("utf8"), new.encode("utf8"))
        changed[path] = result
    return changed


def apply() -> dict:
    edited = preflight()
    counts = {"semantic_runtime_assets_moved": 0, "duplicate_materials_archived": 0,
              "references_updated_in": len(edited)}
    for old, new in MOVES:
        source = ASSETS / old
        target = ASSETS / new
        digest = sha(source)
        target.parent.mkdir(parents=True, exist_ok=True)
        source.rename(target)
        if digest != sha(target):
            raise RuntimeError("File content changed during semantic move: " + old)
        counts["semantic_runtime_assets_moved"] += 1
    DUPLICATE_ARCHIVE.parent.mkdir(parents=True, exist_ok=True)
    DUPLICATE.rename(DUPLICATE_ARCHIVE)
    if sha(DUPLICATE_ARCHIVE) != sha(CANONICAL):
        raise RuntimeError("Archived material content mismatches canonical")
    counts["duplicate_materials_archived"] = 1
    for path, data in edited.items():
        copy = ARCHIVE / "semantic-text-before" / path.relative_to(REPO)
        copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, copy)
        staging = path.with_name(path.name + ".layout-tmp")
        staging.write_bytes(data)
        os.replace(staging, path)
    return counts


def verify() -> dict:
    for old, new in MOVES:
        if (ASSETS/old).exists() or not (ASSETS/new).is_file():
            raise RuntimeError(f"Semantic migration incomplete: {old} -> {new}")
    if DUPLICATE.exists() or sha(DUPLICATE_ARCHIVE) != sha(CANONICAL):
        raise RuntimeError("Duplicate material was not archived unchanged")
    for relative, pairs in REFS.items():
        data = (REPO / relative).read_bytes()
        for old, new in pairs:
            if (b'"' + old.encode() + b'"') in data or new.encode() not in data:
                raise RuntimeError(f"Stale runtime reference: {relative} {old}")
    return {"semantic_assets_verified": len(MOVES),
            "duplicate_material_archived_and_verified": True,
            "runtime_references_verified": len(REFS)}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    a = p.add_mutually_exclusive_group()
    a.add_argument("--apply", action="store_true")
    a.add_argument("--verify", action="store_true")
    opts = p.parse_args()
    if opts.verify:
        result = verify()
    elif opts.apply:
        result = apply()
        result.update(verify())
    else:
        edited = preflight()
        result = {"mode":"dry_run", "moves":list(MOVES),
                  "duplicate_to_archive":str(DUPLICATE),
                  "text_references_to_update": list(map(str,edited))}
    print(json.dumps(result, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
