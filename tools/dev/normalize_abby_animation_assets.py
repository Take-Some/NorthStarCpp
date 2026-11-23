#!/usr/bin/env python3
"""Separate source-origin metadata from NorthStar's installed Abby animation.

The installed NEF8/YCD remains byte-identical in its *compressed animation
body*, stable clip identifiers, bind dependencies, frame counts and timing.
Original import references are kept only under a private out/ provenance
manifest (never in the cooked asset, shipped VFS or public catalog).

Safe to run repeatedly. --apply changes the runtime YCD only after audits.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import os
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE_FILE = (
    ROOT / "engine/northstarcpp/resources/sharedAssets/characters/abby"
    / "animations/mm-explore.ycd"
)
PRIVATE = (
    ROOT / "out/tlou2_native/abby_original"
    / "mm_explore_runtime_provenance.json"
)
DISALLOWED = re.compile(
    r"tlou2|naughty[ _-]*dog|the[ _-]*last[ _-]*of[ _-]*us|"
    r"orbisanim|actor97|[.]pak|[.]psarc|northstar[.]pc://", re.I
)


def hexdigest(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def unpack(asset: bytes):
    if asset[:4] != b"NEF8" or len(asset) < 100:
        raise ValueError("Not a NorthStar YCD")
    stored, plain = struct.unpack_from("<QQ", asset, 16)
    if not 128 <= stored < len(asset) - 33 or plain > 64 * 1024 * 1024:
        raise ValueError("Unbounded or corrupt dictionary payload")
    if asset[4:6] != bytes([2, 5]):
        raise ValueError("Only installed legacy YCD header version is supported")
    body = zlib.decompress(asset[-stored:], wbits=-15)
    if len(body) != plain:
        raise ValueError("Truncated YCD body")
    metadata = json.loads(asset[32:-stored])
    version, count, _table, _strings, _unused, _unused2 = struct.unpack_from(
        "<IIQQQQ", body, 0
    )
    if version != 3 or len(metadata["entries"]) != count:
        raise ValueError("Unexpected legacy skeletal YCD dictionary")
    return asset[:32], asset[-stored:], metadata, hexdigest(body), count


def normalized(metadata: dict) -> dict:
    data = copy.deepcopy(metadata)
    data.pop("source", None)
    data["authored_by"] = "NorthStar Asset Cooking Pipeline"
    data["build_profile"] = "NorthStar.CharacterAnimation"
    for entry in data["entries"]:
        entry_metadata = entry.get("metadata")
        if not isinstance(entry_metadata, dict):
            continue
        entry_metadata.pop("source_clip", None)
        if "codec" in entry_metadata:
            entry_metadata["codec"] = "northstar.animation.trs"
    as_text = json.dumps(data, ensure_ascii=False, separators=(",", ":"))
    if DISALLOWED.search(as_text):
        raise ValueError("An original-game reference remains in the cooked metadata")
    return data


def run(asset: Path = SOURCE_FILE, private: Path = PRIVATE, apply: bool = False):
    raw = asset.read_bytes()
    prefix, body, meta, decompressed_digest, n = unpack(raw)
    cooked_meta = normalized(meta)
    encoded = json.dumps(
        cooked_meta, ensure_ascii=False, separators=(",", ":")
    ).encode("utf8")
    cooked = prefix + encoded + body
    again_prefix, again_body, after, again_digest, again_count = unpack(cooked)
    if (body != again_body or decompressed_digest != again_digest or
            again_count != n or again_prefix != prefix):
        raise AssertionError("Skeletal tracks changed during metadata migration")
    before_clips = [
        (entry["name"], entry.get("stable_id"), entry.get("entry_ref"),
         entry.get("dependencies"))
        for entry in meta["entries"]
    ]
    after_clips = [
        (entry["name"], entry.get("stable_id"), entry.get("entry_ref"),
         entry.get("dependencies"))
        for entry in after["entries"]
    ]
    if before_clips != after_clips:
        raise ValueError("Cook broke stable animation clip or bind identifiers")
    altered = raw != cooked
    provenance = {
        "schema": "northstar.import.private_ycd_source_index.v1",
        "original_installed_ycd_sha256": hexdigest(raw),
        "cooked_ycd_sha256": hexdigest(cooked),
        "identical_decompressed_skeletal_body_sha256": decompressed_digest,
        "clip_count": n,
        "original_source_bank": meta.get("source", ""),
        "clips": [{
            "name": entry["name"],
            "source_clip": entry.get("metadata", {}).get("source_clip", ""),
            "original_codec_label": entry.get("metadata", {}).get("codec", ""),
            "stable_id": entry.get("stable_id"),
        } for entry in meta["entries"]],
    }
    if apply and altered:
        private.parent.mkdir(parents=True, exist_ok=True)
        if private.exists():
            previous = json.loads(private.read_text("utf8"))
            if (previous.get("original_installed_ycd_sha256") !=
                    provenance["original_installed_ycd_sha256"]):
                raise FileExistsError("Existing private audit refers to another asset")
        else:
            temp = private.with_suffix(".partial")
            temp.write_text(json.dumps(
                provenance, ensure_ascii=False, indent=2
            ) + "\n", encoding="utf8")
            os.replace(temp, private)
        temporary = asset.with_suffix(".ycd.cooking")
        temporary.write_bytes(cooked)
        os.replace(temporary, asset)
        if asset.read_bytes() != cooked:
            raise IOError("After-write cooked YCD mismatch")
    print("NORTHSTAR_YCD_METADATA", json.dumps({
        "changed": altered, "applied": bool(apply and altered),
        "clip_count": n,
        "identical_animation_body": True,
        "clean_metadata": True,
        "original_sha256": hexdigest(raw),
        "cooked_sha256": hexdigest(cooked),
    }, ensure_ascii=False))
    return cooked_meta


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--asset", type=Path, default=SOURCE_FILE)
    parser.add_argument("--private", type=Path, default=PRIVATE)
    parser.add_argument("--apply", action="store_true")
    options = parser.parse_args()
    run(options.asset, options.private, options.apply)
