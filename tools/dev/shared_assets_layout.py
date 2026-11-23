#!/usr/bin/env python3
"""Inventory and guarded migration of engine-owned built-in asset VFS paths.

Never moves dirty files, private/untracked imports or assets containing
unresolved references. Does not stage, commit or push. Use --dry-run first.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
ROOT = REPO / "engine/northstarcpp/resources/sharedAssets"
MIGRATIONS = {
    "materials/weapon_pistol.ymat": "materials/weapon/pistol.ymat",
    "materials/weapon_rifle_mini14.ymat": "materials/weapon/rifle_mini14.ymat",
    "materials/weapon_shell.ymat": "materials/weapon/shell.ymat",
    "shaders/game_debug_lines.frag": "shaders/debug/game_debug_lines.frag",
    "shaders/game_debug_lines.vert": "shaders/debug/game_debug_lines.vert",
    "shaders/newviso_first_scene.frag": "shaders/legacy/newviso_first_scene.frag",
    "shaders/newviso_first_scene.vert": "shaders/legacy/newviso_first_scene.vert",
    "textures/sky_clouds_v2.ytd": "textures/sky/sky_clouds_v2.ytd",
}
# Only these sources contain old runtime paths and have been independently
# inspected. Other references cause a refusal rather than broad rewrites.
ALLOWED_REWRITE = {
    "tests/material_resources_smoke.cpp",
    "tests/editor_asset_thumbnails_smoke.cpp",
    "tools/dev/refine_shared_asset_categories.py",
}
IGNORED_DIRS = {".git", "out", "vendor", "node_modules", "__pycache__", ".idea"}
TEXT_SUFFIXES = {
    ".cpp", ".hpp", ".h", ".c", ".py", ".js", ".ts", ".json", ".xml", ".nui",
    ".nprefab", ".nvehicle", ".ymat", ".md", ".txt", ".cmake", ".css", ".html",
    ".mjs", ".cjs", ".yaml", ".yml", ".glsl", ".hlsl", ".frag", ".vert", ".comp",
}


def git(*args: str) -> str:
    result = subprocess.run(["git", *args], cwd=REPO, check=True, capture_output=True)
    return result.stdout.decode("utf-8", "replace").strip()


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def files() -> list[Path]:
    # Exclude build output and vendor; text search is bounded by file size.
    out = []
    for folder, names, filenames in os.walk(REPO):
        names[:] = [name for name in names if name not in IGNORED_DIRS]
        for filename in filenames:
            p = Path(folder) / filename
            if p == Path(__file__).resolve():
                continue
            if p.suffix.lower() not in TEXT_SUFFIXES and p.name != "CMakeLists.txt":
                continue
            try:
                if p.stat().st_size <= 2_000_000:
                    out.append(p)
            except OSError:
                pass
    return out


def audit() -> tuple[list[dict], list[str]]:
    catalog = files()
    findings = []
    blockers = []
    for src, dst in MIGRATIONS.items():
        source = ROOT / src
        target = ROOT / dst
        if not source.is_file():
            if target.is_file():
                findings.append({"from": src, "to": dst, "status": "already-moved",
                                 "sha256": sha256(target), "references": []})
                continue
            blockers.append("Missing source and destination: " + src)
            continue
        if target.exists():
            blockers.append("Destination already exists: " + dst)
            continue
        rel = source.relative_to(REPO).as_posix()
        if not git("ls-files", "--", rel):
            blockers.append("Source is untracked/private: " + src)
            continue
        if git("status", "--porcelain", "--", rel):
            blockers.append("Source has pre-existing modifications: " + src)
            continue
        # Only exact VFS path usage (not coincidentally equal leaf names).
        references = []
        for p in catalog:
            if p == source:
                continue
            try:
                b = p.read_bytes()
                if b"\0" in b[:4096]:
                    continue
                text = b.decode("utf-8")
            except (UnicodeError, OSError):
                continue
            if src in text:
                name = p.relative_to(REPO).as_posix()
                count = text.count(src)
                references.append({"file": name, "count": count})
                if name not in ALLOWED_REWRITE and not name.startswith("docs/"):
                    blockers.append(f"Unallowlisted reference: {src} in {name}")
        findings.append({
            "from": src, "to": dst, "size": source.stat().st_size,
            "sha256": sha256(source), "references": references, "status": "ready",
        })
    # NEF8/YDD/YTD may embed literal VFS locations. Rewriting arbitrary
    # binary blobs is unsafe: block the move instead of corrupting metadata.
    needles = {old: (old.encode("utf-8"), old.encode("utf-16le"))
               for old in MIGRATIONS}
    for path in ROOT.rglob("*"):
        if not path.is_file():
            continue
        data = path.read_bytes()
        if b"\x00" not in data[:4096] and path.suffix.lower() in TEXT_SUFFIXES:
            continue
        for old, patterns in needles.items():
            if any(pattern in data for pattern in patterns):
                blockers.append(
                    "Binary VFS reference: " + old + " in "
                    + path.relative_to(ROOT).as_posix())
    return findings, blockers


def verify(manifest_path: Path) -> dict:
    if not manifest_path.is_file():
        raise RuntimeError("Migration manifest is missing: " + str(manifest_path))
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    moves = manifest.get("moves", [])
    if len(moves) != len(MIGRATIONS):
        raise RuntimeError("Migration manifest does not cover all planned moves")
    for item in moves:
        src, dst = item["from"], item["to"]
        if MIGRATIONS.get(src) != dst:
            raise RuntimeError("Unexpected move in manifest: " + src)
        if (ROOT / src).exists() or not (ROOT / dst).is_file():
            raise RuntimeError("Moved resource is absent or duplicated: " + src)
        if sha256(ROOT / dst) != item["sha256"]:
            raise RuntimeError("Moved asset digest mismatch: " + dst)
    for name in ALLOWED_REWRITE:
        payload = (REPO / name).read_bytes()
        for src in MIGRATIONS:
            # One old name per weapon in the explicit runtime alias smoke
            # is intentional; active material-loading references were migrated.
            expected = int(name == "tests/material_resources_smoke.cpp"
                           and src.startswith("materials/weapon_"))
            if payload.count(src.encode()) != expected:
                raise RuntimeError("Stale/unexpected references: " + src + " in " + name)
    # Verify actual redistributable catalog; the .nsp index must carry the
    # new names while still excluding locally licensed traffic imports.
    import importlib.util
    spec = importlib.util.spec_from_file_location("northstar_pack_nsp",
                                                 REPO / "tools/pack_nsp.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    names = {row[0] for row in module.inventory(ROOT)}
    for src, dst in MIGRATIONS.items():
        if src in names or dst not in names:
            raise RuntimeError("NSP catalog did not follow move: " + src)
    for forbidden in ("materials/original_traffic.ymat",
                      "materials/original_traffic.ymat.xml",
                      "textures/vehicle_lab/original_traffic.ytd"):
        if forbidden in names:
            raise RuntimeError("Private licensed import leaked into NSP: " + forbidden)
    return {"sha256_verified": len(moves), "nsp_inventory_entries": len(names),
            "runtime_references_checked": len(ALLOWED_REWRITE),
            "private_imports_excluded": True}


def main() -> int:
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--apply", action="store_true")
    group.add_argument("--verify", action="store_true")
    parser.add_argument("--manifest", default="docs/SHARED_ASSETS_MIGRATION_2026-11-23.json")
    args = parser.parse_args()
    if args.verify:
        print(json.dumps(verify(REPO / args.manifest), indent=2))
        return 0
    findings, blockers = audit()
    print(json.dumps({"moves": findings, "blockers": blockers},
                     indent=2, ensure_ascii=False))
    if blockers:
        return 2
    if not args.apply:
        return 0
    if (REPO / args.manifest).exists() or any(
        item["status"] != "ready" for item in findings
    ):
        raise RuntimeError("Migration has already run; use --verify")
    rewritten = {}
    for name in ALLOWED_REWRITE:
        p = REPO / name
        original = p.read_bytes()
        data = original
        for src, dst in MIGRATIONS.items():
            data = data.replace(src.encode("utf-8"), dst.encode("utf-8"))
        if data != original:
            rewritten[name] = original
            p.write_bytes(data)  # Preserve pre-existing CRLF and local edits.
    moved = []
    try:
        for item in findings:
            if item["status"] == "already-moved":
                continue
            src, dst = ROOT / item["from"], ROOT / item["to"]
            dst.parent.mkdir(parents=True, exist_ok=True)
            src.rename(dst)
            if sha256(dst) != item["sha256"]:
                raise RuntimeError("Hash mismatch after move: " + item["to"])
            moved.append(item)
        output = REPO / args.manifest
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps({
            "schema": "northstarcpp.shared_assets.migration.v1",
            "moves": [{k: v for k, v in item.items() if k != "status"} for item in moved],
            "rewritten": sorted(rewritten),
            "note": "Previous references must be migrated; no old-path asset duplicates.",
        }, indent=2), encoding="utf-8")
        print(f"PASS: relocated {len(moved)} clean tracked assets with preserved hashes")
    except Exception:
        for item in reversed(moved):
            (ROOT / item["to"]).rename(ROOT / item["from"])
        for name, original in rewritten.items():
            (REPO / name).write_bytes(original)
        raise
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
