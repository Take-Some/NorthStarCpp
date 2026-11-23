#!/usr/bin/env python3
"""Cook a clean NorthStar animation-channel cache from verified local imports.

The source archive is private. Cooked NEF8 assets MUST NOT carry
vendor/game names, origin paths, import tool identifiers or source URLs.
The complete source mapping is written ONLY to the private provenance JSON.
This is an unmapped YCD v4 channel cache, not a playable skeleton YCD v3.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from blake3 import blake3

SOURCE = ROOT / "out/tlou2_native/abby_original/source_channels_ycd_v4"
DEST = ROOT / "out/northstar_import/characters/abby/animations/channel_cache"
PRIVATE = ROOT / "out/tlou2_native/abby_original/northstar_channel_cook_provenance.json"
SHARED = ROOT / "engine/northstarcpp/resources/sharedAssets"
BANNED = re.compile(
    r"tlou2|the[ _-]*last[ _-]*of[ _-]*us|naughty[ _-]*dog|"
    r"orbisanim|actor97|"
    r"[.]psarc|[.]pak|northstar[.]pc://", re.I)

# Gameplay-oriented categories. No original bank name is copied into
# cooked asset names or metadata.
BANK_ROLES = {
    "anim-abby-inspect-paper": "interaction_paper",
    "anim-abby-player-backpack": "equipment_backpack",
    "anim-abby-player-bindpose": "reference",
    "anim-abby-player-braid-collider": "hair_physics",
    "anim-abby-player-doors-extra": "interaction_door",
    "anim-abby-player-facial": "facial",
    "anim-abby-player-gestures": "gestures",
    "anim-abby-player-hands": "hands",
    "anim-abby-player-ladder": "climbing_ladder",
    "anim-abby-player-mm-balance": "locomotion_balance",
    "anim-abby-player-mm-explore": "locomotion_explore",
    "anim-abby-player-mm-shimmy": "climbing_ledge",
    "anim-abby-player-mm-tense": "locomotion_tense",
    "anim-abby-player-mm-wade": "locomotion_water",
    "anim-abby-player-pickups": "interaction_pickup",
    "anim-abby-player-rope": "interaction_rope",
    "anim-abby-workbench-boar": "crafting_bench_01",
    "anim-abby-workbench-crossbow": "crafting_bench_02",
    "anim-abby-workbench-dblbarrel": "crafting_bench_03",
    "anim-abby-workbench-military": "crafting_bench_04",
    "anim-abby-workbench-velazquez": "crafting_bench_05",
    "anim-abby-workbench": "crafting_bench_common",
}

def fingerprint(blob: bytes) -> str:
    return hashlib.sha256(blob).hexdigest()


def verify_body(asset: bytes) -> tuple[bytes, int, int, int]:
    if len(asset) < 96 or asset[:4] != b"NEF8":
        raise ValueError("Invalid NorthStar resource header")
    compressed, plain = struct.unpack_from("<QQ", asset, 16)
    if compressed < 8 or plain > 64 * 1024 * 1024 or (
        compressed + 64 >= len(asset)
    ):
        raise ValueError("Invalid channel dictionary sizes")
    body = zlib.decompress(asset[-compressed:], wbits=-15)
    if len(body) != plain or blake3(body).digest() != asset[32:64]:
        raise ValueError("Invalid compressed channel dictionary digest")
    version, count, _table, _strings, _mask, _payload = struct.unpack_from(
        "<IIQQQQ", body, 0
    )
    if version != 4 or count != 1:
        raise ValueError("Only 1-clip YCD v4 source-channel cache is permitted")
    tracks, frames = struct.unpack_from("<II", body, 64)
    if tracks < 1 or tracks > 32 or frames < 1 or frames > 12000:
        raise ValueError("Unreasonable raw-channel matrix")
    return asset[-compressed:], tracks, frames, plain


def neutralize(asset: bytes, logical_path: str, entry_name: str) -> bytes:
    compressed, tracks, frames, uncompressed = verify_body(asset)
    metadata = {
        "schema": "newengine.asset.list_file.header_metadata",
        "logical_path": logical_path,
        "content_kind": "northstar.animation.channel_cache",
        "format_version": 4,
        "rig": "characters/abby/models/abby.ymt",
        "joint_binding": "unresolved",
        "playable": False,
        "frames": frames,
        "tracks": tracks,
        "entries": [{"name": entry_name, "dependencies": []}],
    }
    payload = json.dumps(metadata, ensure_ascii=False, separators=(",", ":")
                         ).encode("utf8")
    if BANNED.search(payload.decode("utf8")):
        raise AssertionError("Original-game text leaked into imported asset")
    # Retain the full validated v4 body without changing one channel value.
    result = asset[:64] + payload + compressed
    _, other_tracks, other_frames, other_plain = verify_body(result)
    if (tracks, frames, uncompressed) != (
        other_tracks, other_frames, other_plain
    ):
        raise ValueError("Loss of channel-cache semantics during cooking")
    return result


def cook(source: Path = SOURCE, dest: Path = DEST,
         private: Path = PRIVATE, limit: int = 0) -> dict:
    source = source.resolve()
    dest = dest.resolve()
    private = private.resolve()
    if dest.is_relative_to(source) or dest.is_relative_to(SHARED.resolve()):
        raise ValueError("Source-track v4 must never overwrite runtime assets")
    if private.is_relative_to(dest):
        raise ValueError("Private source mapping cannot reside in cooked files")
    manifest = json.loads((source / "manifest.json").read_text("utf8"))
    records = manifest["files"]
    if limit:
        records = records[:limit]
    cooked = []
    source_map = []
    used = set()
    for source_record in records:
        old_path = source / source_record["file"]
        bank = old_path.parent.name
        if bank not in BANK_ROLES:
            raise ValueError(f"Unmapped source category: {bank}")
        role = BANK_ROLES[bank]
        stem = old_path.stem
        if not re.fullmatch(r"clip_[0-9]{5}", stem):
            raise ValueError(f"Untrusted clip identifier: {stem}")
        relative = Path(role) / (stem + ".ycd")
        if relative.as_posix() in used:
            raise ValueError("Duplicate cooked animation reference")
        used.add(relative.as_posix())
        target = dest / relative
        logical = "characters/abby/animations/channel_cache/" + (
            relative.as_posix()
        )
        original = old_path.read_bytes()
        encoded = neutralize(original, logical, stem)
        expected = source_record["frames"]
        if verify_body(encoded)[2] != expected:
            raise ValueError("Frame mismatch to private import manifest")
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.exists():
            if target.read_bytes() != encoded:
                raise FileExistsError(f"Cook collision: {target}")
        else:
            temp = target.with_suffix(".partial")
            temp.write_bytes(encoded)
            os.replace(temp, target)
        if target.read_bytes() != encoded:
            raise RuntimeError("Cook verification mismatch")
        cooked.append({
            "path": relative.as_posix(),
            "sha256": fingerprint(encoded),
            "bytes": len(encoded),
            "playable": False,
            "frames": expected,
            "tracks": source_record["verified_raw_channels"],
        })
        source_map.append({
            "cooked_path": logical,
            "original_clip": source_record["original_clip"],
            "original_bank": source_record["source_bank"],
            "original_ice_sha256": source_record["source_ice_sha256"],
            "original_pak_sha256": source_record["source_pak_sha256"],
            "input_v4_sha256": fingerprint(original),
            "output_v4_sha256": fingerprint(encoded),
        })
    public = {
        "schema": "northstar.animation.channel_cache.catalog.v1",
        "format": "YCD v4",
        "rig": "characters/abby/models/abby.ymt",
        "playable": False,
        "requires_complete_joint_mapping": True,
        "assets": cooked,
    }
    private_doc = {
        "schema": "northstar.import.private_source_mapping.v1",
        "stage_manifest_sha256": fingerprint(
            (source / "manifest.json").read_bytes()
        ),
        "count": len(source_map),
        "mapping": source_map,
    }
    dest.mkdir(parents=True, exist_ok=True)
    catalog = json.dumps(public, indent=2, ensure_ascii=False) + "\n"
    if BANNED.search(catalog):
        raise AssertionError("The public NorthStar catalog has source data")
    (dest / "catalog.json").write_text(catalog, encoding="utf8")
    private.parent.mkdir(parents=True, exist_ok=True)
    private.write_text(json.dumps(
        private_doc, indent=2, ensure_ascii=False
    ) + "\n", encoding="utf8")
    print("NORTHSTAR_CHANNEL_COOK", json.dumps({
        "files": len(cooked), "clean_names": True,
        "playable": False, "private_source_mapping": True,
        "catalog": str(dest / "catalog.json"),
    }, ensure_ascii=False))
    return public


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--dest", type=Path, default=DEST)
    parser.add_argument("--private", type=Path, default=PRIVATE)
    parser.add_argument("--limit", type=int, default=0)
    options = parser.parse_args()
    cook(options.source, options.dest, options.private, options.limit)
