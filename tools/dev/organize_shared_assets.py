#!/usr/bin/env python3
"""Safely separate NorthStarCpp shared runtime assets from imported sources.

Default action is a read-only plan. --apply moves *only* private import-source
directories and stale .bak-* siblings, updates import-tool source paths and QA,
then verifies hashes. Never removes/renames live VFS-visible assets.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from shared_asset_locations import RUNTIME, ELLIE_SOURCE, ISAAC_SOURCE, SKY_SOURCE

SOURCE_MOVES = (
    (RUNTIME / "characters/ellie/source", ELLIE_SOURCE),
    (RUNTIME / "characters/isaac/source", ISAAC_SOURCE),
    (RUNTIME / "textures/sky/source", SKY_SOURCE),
)
BACKUP_ROOT = ROOT / ".northstarcpp/backups/sharedAssets-layout-20261119"

# These are literal edits to the original import tools and file-based
# acceptance tests. No binary NEF8, project scene, VFS path or C++ ABI changes.
CODE_EDITS = {
    "tools/native_pak.py": [
        ('"engine/northstarcpp/resources/sharedAssets/characters/ellie/source/actor97"',
         '"../Shared/Source/NorthStarCpp/characters/ellie/actor97"'),
    ],
    "tools/native_animation_sources.py": [
        ('from native_mesh_preview import BASE', 'from native_mesh_preview import BASE\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_mesh_parts.py": [
        ('from native_mesh_preview import read_meshes, build_nvrm, pack_nef8_v2, BASE',
         'from native_mesh_preview import read_meshes, build_nvrm, pack_nef8_v2, BASE\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_mesh_preview.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_vram_extract.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_ymat.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_ytd.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_fullres_ellie.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('ELLIE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_fullres_isaac.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ISAAC_SOURCE'),
        ('BASE/"source/', 'ISAAC_SOURCE/"'),
    ],
    "tools/native_texturedict.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import CHARACTER_SOURCES, ELLIE_SOURCE'),
        ('base/"source/', '(CHARACTER_SOURCES/character)/"'),
        ('ELLIE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tools/native_isaac.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import ISAAC_SOURCE'),
        ('root/"source/', 'ISAAC_SOURCE/"'),
        ('a.output/"source/', 'ISAAC_SOURCE/"'),
    ],
    "tools/native_sky.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import SKY_SOURCE'),
        ('out/"source/', 'SKY_SOURCE/"'),
    ],
    "tools/sky_png_previews.py": [
        ('from pathlib import Path', 'from pathlib import Path\nfrom shared_asset_locations import SKY_SOURCE'),
        ('OUTPUT/"source/', 'SKY_SOURCE/"'),
    ],
    "tests/ellie_native_extraction_smoke.py": [
        ('sys.path.insert(0,str(ROOT/"tools"))', 'sys.path.insert(0,str(ROOT/"tools"))\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source"', 'ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tests/ellie_native_material_skin_smoke.py": [
        ('sys.path.insert(0,str(ROOT/"tools"))', 'sys.path.insert(0,str(ROOT/"tools"))\nfrom shared_asset_locations import ELLIE_SOURCE'),
        ('BASE/"source/', 'ELLIE_SOURCE/"'),
    ],
    "tests/isaac_native_assets_smoke.py": [
        ('sys.path.insert(0,str(ROOT/"tools"))', 'sys.path.insert(0,str(ROOT/"tools"))\nfrom shared_asset_locations import ISAAC_SOURCE'),
        ('BASE/"source/', 'ISAAC_SOURCE/"'),
    ],
    "tests/sky_assets_smoke.py": [
        ('sys.path.insert(0,str(ROOT/"tools"))', 'sys.path.insert(0,str(ROOT/"tools"))\nfrom shared_asset_locations import SKY_SOURCE'),
        ('BASE/"source/', 'SKY_SOURCE/"'),
    ],
    "engine/northstarcpp/resources/sharedAssets/characters/README.md": [
        ('in `characters/ellie/source/` (excluded from NSP archive and Git).',
         'in `Shared/Source/NorthStarCpp/characters/ellie/` (outside the runtime VFS and Git).'),
    ],
}


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as reader:
        for block in iter(lambda: reader.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def assets(root: Path):
    return sorted((x for x in root.rglob("*") if x.is_file()), key=lambda p:p.as_posix().lower())


def inventory(root: Path) -> dict[str, str]:
    return {p.relative_to(root).as_posix():digest(p) for p in assets(root)}


def prepare_edits() -> dict[Path, bytes]:
    writes = {}
    for relative, rules in CODE_EDITS.items():
        file = ROOT / relative
        data = file.read_bytes()
        crlf = b"\r\n" in data
        result = data
        for before, after in rules:
            old = before.encode("utf8").replace(b"\n", b"\r\n" if crlf else b"\n")
            new = after.encode("utf8").replace(b"\n", b"\r\n" if crlf else b"\n")
            count = result.count(old)
            if count < 1:
                raise RuntimeError(f"Expected edit missing in {relative}: {before!r}")
            result = result.replace(old, new)
        if result != data:
            writes[file] = result
    return writes


def verify() -> dict:
    if any(old.exists() for old, _ in SOURCE_MOVES):
        raise RuntimeError("Legacy source directories remain under sharedAssets")
    if any(not dest.is_dir() for _, dest in SOURCE_MOVES):
        raise RuntimeError("A canonical source directory is missing")
    leftovers = [x for x in assets(RUNTIME) if ".bak-" in x.name]
    if leftovers:
        raise RuntimeError("Unarchived .bak-* files inside runtime sharedAssets")
    for p in list(assets(RUNTIME)):
        if p.suffix.lower() in {".pak", ".iceanim", ".vram"}:
            raise RuntimeError("Raw private import source remains in runtime VFS: " + str(p))
    return {
        "canonical_source_counts": {
            str(dst.relative_to(dst.parents[2])):len(assets(dst)) for _,dst in SOURCE_MOVES
        },
        "runtime_backup_files_remaining": len(leftovers),
        "raw_private_sources_in_runtime": 0,
    }


def rewrite_local_sidecars(root: Path, before: Path, after: Path) -> int:
    old = str(before)
    old_posix = before.as_posix()
    new = str(after)
    new_posix = after.as_posix()
    count = 0
    for path in root.rglob("*.json"):
        data = path.read_text(encoding="utf8")
        new_data = data.replace(old.replace("\\", "\\\\"), new.replace("\\", "\\\\"))
        new_data = new_data.replace(old_posix, new_posix)
        if new_data != data:
            path.write_text(new_data, encoding="utf8")
            count += 1
    return count


def apply() -> dict:
    writes = prepare_edits()  # preflight all source-code edits
    pairs = []
    for old, dst in SOURCE_MOVES:
        if not old.is_dir() or dst.exists():
            raise RuntimeError(f"Source missing or target already exists: {old} -> {dst}")
        if old.is_symlink():
            raise RuntimeError(f"Refusing symlink source: {old}")
        pairs.append((old, dst, inventory(old)))
    old_backups = [p for p in assets(RUNTIME) if ".bak-" in p.name]
    for backup in old_backups:
        dst = BACKUP_ROOT / backup.relative_to(RUNTIME)
        if dst.exists():
            raise RuntimeError("Backup archive collision: " + str(dst))
    for old, dst, _ in pairs:
        dst.parent.mkdir(parents=True, exist_ok=True)
        old.rename(dst)
    checked = 0
    updated_reports = 0
    for old, dst, hashes in pairs:
        current = inventory(dst)
        if current != hashes:
            raise RuntimeError(f"Byte-for-byte source migration mismatch: {dst}")
        checked += len(current)
        updated_reports += rewrite_local_sidecars(dst, old, dst)
    for backup in old_backups:
        dst = BACKUP_ROOT / backup.relative_to(RUNTIME)
        dst.parent.mkdir(parents=True, exist_ok=True)
        checksum = digest(backup)
        backup.rename(dst)
        if digest(dst) != checksum:
            raise RuntimeError("Archived .bak-* checksum mismatch")
    for original, data in writes.items():
        backup = BACKUP_ROOT / "text-before" / original.relative_to(ROOT)
        backup.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(original, backup)
        temporary = original.with_name(original.name + ".layout-tmp")
        temporary.write_bytes(data)
        os.replace(temporary, original)
    outcome = verify()
    outcome.update({
        "migrated_source_files_verified": checked,
        "archived_stale_backups": len(old_backups),
        "source_sidecars_rebased": updated_reports,
        "import_tools_and_tests_updated": len(writes),
    })
    report = BACKUP_ROOT / "migration_report.json"
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(outcome, indent=2, ensure_ascii=False) + "\n", encoding="utf8")
    return outcome


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    g = p.add_mutually_exclusive_group()
    g.add_argument("--apply", action="store_true")
    g.add_argument("--verify", action="store_true")
    args = p.parse_args()
    if args.verify:
        data = verify()
    elif args.apply:
        data = apply()
    else:
        writes = prepare_edits()
        src = [(str(a),str(b),len(assets(a))) for a,b in SOURCE_MOVES]
        data = {"mode":"dry_run", "source_moves":src,
                "archived_backup_count":len([p for p in assets(RUNTIME) if ".bak-" in p.name]),
                "source_file_edits":len(writes),
                "live_vfs_asset_moves":0}
    print(json.dumps(data, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
