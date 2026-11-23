#!/usr/bin/env python3
"""Non-destructive UE -> NorthStar project migration bootstrap.

This never interprets Unreal binary .uasset or .umap as native engine assets.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
from tools.dev.scene_binary import encode_legacy_template, validate_nef8_scene

SCHEMA = "northstar.unreal_migration.v1"
EXCLUDED = {"Binaries", "DerivedDataCache", "Intermediate", "Saved", ".git", ".vs"}
EXTENSIONS = {".uasset", ".umap", ".h", ".cpp", ".cs", ".ini", ".uproject",
              ".md", ".png", ".xml", ".ico", ".rc"}


def safe_dir(path: Path) -> Path:
    if path.is_symlink() or path.is_junction() or not path.is_dir():
        raise ValueError("Project path must be an existing, non-redirected directory: " + str(path))
    return path.resolve()


def blob(data: object) -> bytes:
    return (json.dumps(data, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")


def write_new(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("xb") as file:
        file.write(data)


def map_setting(path: Path, key: str) -> str:
    if not path.is_file():
        return ""
    for line in path.read_text("utf-8-sig", errors="replace").splitlines():
        match = re.match(r"^\s*" + re.escape(key) + r"\s*=\s*(\S+)", line)
        if match:
            return match.group(1).split(".", 1)[0]
    return ""


def hint(rel: Path) -> str:
    parts = [p.lower() for p in rel.parts]
    name = rel.stem.lower()
    if rel.suffix.lower() == ".umap":
        return "level"
    if rel.suffix.lower() in (".cpp", ".h"):
        return "unreal_cpp"
    if rel.suffix.lower() != ".uasset":
        return "configuration_or_source"
    if name.startswith(("bp_", "abp_", "wbp_")) or "blueprints" in parts:
        return "blueprint_or_graph"
    if name.startswith(("t_", "tx_")) or "textures" in parts:
        return "texture_candidate"
    if name.startswith(("sk_", "sm_")) or "meshes" in parts:
        return "mesh_candidate"
    if name.startswith(("a_", "as_", "am_", "bs_")) or "animations" in parts:
        return "animation_candidate"
    if name.startswith(("mi_", "m_", "mm_")) or "materials" in parts:
        return "material_candidate"
    if "sounds" in parts or name.startswith(("s_", "sc_", "cue_")):
        return "audio_candidate"
    return "unclassified_unreal_package"


def scan(source: Path, hash_content: bool = False) -> dict:
    source = safe_dir(source)
    project_files = sorted(source.glob("*.uproject"))
    if len(project_files) != 1:
        raise ValueError("Expected exactly one .uproject at source root")
    uproject = project_files[0]
    settings = json.loads(uproject.read_text("utf-8-sig"))
    files = []
    count = 0
    for file in sorted(source.rglob("*")):
        rel = file.relative_to(source)
        if any(p in EXCLUDED for p in rel.parts):
            continue
        if file.is_symlink() or file.is_junction():
            raise ValueError("Source contains redirected file: " + str(file))
        if not file.is_file() or file.suffix.lower() not in EXTENSIONS:
            continue
        count += 1
        if count > 200000:
            raise ValueError("Too many source files")
        item = {"path": rel.as_posix(), "bytes": file.stat().st_size,
                "category_hint": hint(rel)}
        if hash_content:
            digest = hashlib.sha256()
            with file.open("rb") as stream:
                for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                    digest.update(chunk)
            item["sha256"] = digest.hexdigest()
        files.append(item)
    cfg = source / "Config" / "DefaultEngine.ini"
    return {
        "schema": SCHEMA, "source_root": str(source), "uproject": uproject.name,
        "unreal_engine_association": str(settings.get("EngineAssociation", "unknown")),
        "modules": settings.get("Modules", []),
        "enabled_plugins": [p["Name"] for p in settings.get("Plugins", [])
                            if p.get("Enabled") and "Name" in p],
        "editor_startup_map": map_setting(cfg, "EditorStartupMap"),
        "game_default_map": map_setting(cfg, "GameDefaultMap"),
        "file_count": len(files),
        "source_bytes": sum(f["bytes"] for f in files),
        "extensions": dict(Counter(Path(x["path"]).suffix.lower() for x in files)),
        "category_hints": dict(Counter(x["category_hint"] for x in files)),
        "files": files,
        "status": {
            "unreal_packages": "pending Unreal Editor export",
            "unreal_levels": "pending Unreal actor/transform export",
            "unreal_blueprints": "requires semantic V8/C++ gameplay port",
            "native_assets": "not yet generated"
        }
    }


def bootstrap_scene() -> bytes:
    scene = (
        'NorthStarCpp.Scene 2\n'
        'cube "Migration Player" 0 2 0 1.5 4bafd2 1 1\n'
        'cube "Migration Ground" 0 -2.5 0 10 4c6b55 0 0\n'
        'cube "Original Level Pending Export" 6 1 2 1 c9a56e 0 0\n'
    )
    result = encode_legacy_template(scene)
    validate_nef8_scene(result)
    return result


def convert(source: Path, destination: Path, refresh: bool = False,
            hash_content: bool = False) -> dict:
    source = safe_dir(source)
    destination = destination.expanduser().resolve()
    if destination == source or destination in source.parents or source in destination.parents:
        raise ValueError("Source and destination cannot contain one another")
    inventory = scan(source, hash_content=hash_content)
    report = destination / "migration" / "source_manifest.json"
    if destination.exists():
        if not refresh:
            raise FileExistsError("Destination exists; use --refresh: " + str(destination))
        if not report.is_file():
            raise ValueError("Cannot refresh unrelated project")
        old = json.loads(report.read_text("utf-8"))
        if old.get("schema") != SCHEMA or old.get("source_root", "").casefold() != str(source).casefold():
            raise ValueError("Source provenance mismatch")
        report.write_bytes(blob(inventory))
    else:
        destination.mkdir(parents=True)
        write_new(destination / "main.nscn", bootstrap_scene())
        original_thumb = source / "ActionRPG.png"
        if original_thumb.is_file() and original_thumb.stat().st_size <= 4_000_000:
            write_new(destination / "thumbnail.png", original_thumb.read_bytes())
        write_new(destination / "northstarcpp.project.json", blob({
            "schema_version": 1, "engine": "NorthStarCpp",
            "name": "ActionRPG - Unreal Migration",
            "game_mode": "explore", "category": "Games",
            "template": "native-migration",
            "description": "Staging project. Unreal maps, meshes and Blueprints not converted yet.",
            "tags": ["Action RPG", "Unreal Migration", "Gameplay Abilities"],
            "startup_scene": "main.nscn", "asset_root": "assets",
            "state": "migration-staging", "genre": "action-rpg",
            "scripting": {"runtime": "V8", "entry": "scripts/main.js"},
            "providers": {"engine.physics": "jolt", "engine.render": "d3d12"},
            "migration": {"schema": SCHEMA, "source_manifest": "migration/source_manifest.json"}
        }))
        write_new(destination / "assets" / "scripts" / "main.js",
                  ( '// NorthStar bootstrapping only; Unreal gameplay is not ported.\n'
                    'import { Logger } from "@northstar/engine";\n'
                    'Logger.info("[ActionRPG] Unreal import staging; gameplay pending.");\n').encode("utf-8"))
        write_new(report, blob(inventory))
        write_new(destination / "migration" / "unreal_editor_export.py",
                  (ROOT / "tools" / "unreal_editor_export.py").read_bytes())
        write_new(destination / "migration" / "README.md", (
            "# ActionRPG migration\n\n"
            "This native project currently contains a staging scene, not the Unreal game.\n"
            "The original UE files were not changed or relabeled as NorthStar assets.\n"
            "The source_manifest.json lists every source resource with size and an\n"
            "explicitly non-authoritative filename-based type hint.\n\n"
            "Use the installed Unreal Editor with its Python plugin to run\n"
            "migration/unreal_editor_export.py. It generates migration/exports/\n"
            "with FBX, PNG, WAV (where supported) and JSON actor maps.\n"
            "Exported intermediates still need NorthStar native asset cooking\n"
            "into YDR/YDD, YTD, YCD, YMAT and nscn.\n"
            "Blueprints, GAS, UI and Enhanced Input require gameplay rewrites.\n"
        ).encode("utf-8"))
    return {
        "source": str(source), "destination": str(destination),
        "files": inventory["file_count"],
        "unreal_packages": inventory["extensions"].get(".uasset", 0),
        "unreal_maps": inventory["extensions"].get(".umap", 0),
        "native_scene_components": validate_nef8_scene((destination / "main.nscn").read_bytes()),
        "stage": "native bootstrap / inventory; content and gameplay pending",
        "refreshed": refresh
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", type=Path)
    ap.add_argument("--destination", type=Path)
    ap.add_argument("--scan", action="store_true")
    ap.add_argument("--refresh", action="store_true")
    ap.add_argument("--hash", action="store_true")
    args = ap.parse_args(argv)
    try:
        answer = scan(args.source, args.hash) if args.scan else convert(
            args.source, args.destination or ROOT.parent / "Projects" / (args.source.name + "_NorthStar"),
            refresh=args.refresh, hash_content=args.hash)
    except (OSError, ValueError, KeyError, TypeError) as exc:
        ap.exit(2, "Import failed: " + str(exc) + "\n")
    print(json.dumps(answer, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
