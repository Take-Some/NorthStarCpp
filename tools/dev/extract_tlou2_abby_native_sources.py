#!/usr/bin/env python3
"""Read-only selective extraction of original TLOU2R Abby character PAK files.

The installed PSARC remains untouched. All game resources remain private under
the ignored NorthStarCpp/out directory. This is source preservation, NOT
YDD/YMT/YMAT/YTD/YCD conversion or confirmation of playable animations.
"""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.dev.tlou2_psarc_local import DSAR, PSAR

DEFAULT_GAME = Path(r"C:\Games\The Last of Us Part II Remastered")
DEFAULT_DLL = Path(r"C:\msys64\mingw64\bin\liblz4.dll")
DEFAULT_OUTPUT = ROOT / "out/tlou2_native/abby/original"
FILES = (
    "abby-skel.pak",
    "abby-head.pak",
    "abby-simple.pak",
    "abby-arm.pak",
    "abby-pants.pak",
    "abby-default-jacket.pak",
    "abby-braid-nocloth.pak",
    "abby-braid-cloth.pak",
    "abby-backpack.pak",
    "abby-tanktop.pak",
    "anim-abby-player-bindpose.pak",
    "anim-abby-player-mm-explore.pak",
    "anim-abby-player-mm-tense.pak",
    "anim-abby-player-hands.pak",
)

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--liblz4", type=Path, default=DEFAULT_DLL)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--inventory-only", action="store_true")
    args = parser.parse_args()

    archive_path = args.game / "build/pc/main/sp-common.psarc"
    if not archive_path.is_file() or not args.liblz4.is_file():
        parser.error("Missing local source PSARC or LZ4 runtime")

    stream = DSAR(archive_path, args.liblz4)
    try:
        index = PSAR(stream)
        inventory = []
        for name in FILES:
            source = "actor97/" + name
            entry = index.names_map.get(source)
            if entry is None:
                raise FileNotFoundError("Source PAK not indexed: " + source)
            inventory.append((name, source, entry))
        print("SOURCE", archive_path, "ENTRIES", len(index.entries), flush=True)
        print("SELECTED", len(inventory), "BYTES",
              sum(item[2][2] for item in inventory), flush=True)
        if args.inventory_only:
            for name, source, entry in inventory:
                print("FOUND", source, entry[2])
            return 0

        output_root = args.output.resolve()
        if output_root == args.game.resolve() or args.game.resolve() in output_root.parents:
            raise ValueError("Never write extracted resources into the installed game")
        if output_root == archive_path.parent or archive_path.parent in output_root.parents:
            raise ValueError("Output must be separate from source archive directory")

        records = []
        for name, source, entry in inventory:
            if entry[2] > 64 * 1024 * 1024:
                raise ValueError("Unexpectedly large selected PAK: " + source)
            blob = index.read_entry(entry, max_size=64 * 1024 * 1024)
            magic = int.from_bytes(blob[:4], "little")
            if len(blob) < 128 or magic not in (2681, 2685):
                raise ValueError("Invalid native PAK header: " + source)
            checksum = hashlib.sha256(blob).hexdigest()
            output = output_root / "actor97" / name
            output.parent.mkdir(parents=True, exist_ok=True)
            if output.exists():
                if (output.stat().st_size != len(blob) or
                    hashlib.sha256(output.read_bytes()).hexdigest() != checksum):
                    raise FileExistsError("Existing source differs: " + str(output))
                status = "VERIFIED"
            else:
                partial = output.with_suffix(".pak.partial")
                if partial.exists():
                    raise FileExistsError("Incomplete extraction exists: " + str(partial))
                try:
                    partial.write_bytes(blob)
                    if hashlib.sha256(partial.read_bytes()).hexdigest() != checksum:
                        raise IOError("Extraction hash mismatch: " + source)
                    partial.replace(output)
                finally:
                    if partial.exists():
                        partial.unlink()
                status = "EXTRACTED"
            record = {
                "source_archive": str(archive_path),
                "source_entry": source,
                "file": str(output),
                "bytes": len(blob),
                "sha256": checksum,
                "source_type": "NaughtyDogPC_PAK",
                "state": status,
            }
            records.append(record)
            print(status, source, len(blob), checksum[:16], flush=True)

        manifest = output_root / "extraction_manifest.json"
        if manifest.exists():
            existing = json.loads(manifest.read_text("utf8"))
            if existing.get("schema") != "northstar.tlou2r.abby_sources.v1":
                raise FileExistsError("Unexpected existing manifest: " + str(manifest))
        manifest.write_text(
            json.dumps({
                "schema": "northstar.tlou2r.abby_sources.v1",
                "scope": "private-local-only",
                "status": "original_PAK_resources_NOT_converted_NOT_YCD",
                "packages": records,
                "summary": {
                    "files": len(records),
                    "bytes": sum(r["bytes"] for r in records),
                    "types": dict(Counter("animation" if r["source_entry"].split("/")[-1].startswith("anim-")
                                         else "model_component" for r in records)),
                },
            }, ensure_ascii=False, indent=2), encoding="utf8",
        )
        print("MANIFEST", manifest, flush=True)
        return 0
    finally:
        stream.close()


if __name__ == "__main__":
    raise SystemExit(main())
