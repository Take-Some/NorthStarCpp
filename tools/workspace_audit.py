#!/usr/bin/env python3
"""Read-only NorthStar workspace navigation and density audit.

Uses architecture/module_catalog.json as the source of ownership.
Prints inventory / possible organizational hotspots; does not move files.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / "architecture" / "module_catalog.json"
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".hxx", ".inc"}


def direct_files(path: Path) -> list[Path]:
    return sorted((p for p in path.iterdir() if p.is_file()), key=lambda p: p.name.lower()) if path.is_dir() else []


def prefixes(files: list[Path], limit: int) -> dict[str, int]:
    counts = Counter(re.split(r"[_\-.]", p.name, maxsplit=1)[0].lower() for p in files)
    return dict(counts.most_common(limit))


def count_sources(path: Path) -> int:
    return sum(p.is_file() and p.suffix.lower() in SOURCE_SUFFIXES for p in path.rglob("*")) if path.is_dir() else 0


def inventory(limit: int = 15) -> dict:
    catalog = json.loads(CATALOG.read_text(encoding="utf-8"))
    module_root = ROOT / catalog["source_root"]
    ids = set()
    known_top_level = set()
    modules = []
    for entry in catalog["modules"]:
        module_id = entry["id"]
        path = module_root / entry["directory"]
        ids.add(module_id)
        known_top_level.add(Path(entry["directory"]).parts[0])
        modules.append({
            "id": module_id,
            "directory": entry["directory"],
            "kind": entry["kind"],
            "targets": entry.get("targets", []),
            "exists": path.is_dir(),
            "source_files": count_sources(path),
        })
    unowned = sorted(
        p.name for p in module_root.iterdir()
        if p.is_dir() and p.name not in known_top_level
    ) if module_root.is_dir() else []
    tests = direct_files(ROOT / "tests")
    tools = direct_files(ROOT / "tools")
    backup_files = [
        p.relative_to(ROOT).as_posix()
        for p in tests + tools
        if re.search(r"\.bak[-.]|\.pre-[a-z]", p.name, flags=re.IGNORECASE)
    ]
    return {
        "schema": 1,
        "repository": str(ROOT),
        "source_root": catalog["source_root"],
        "catalog_modules": len(modules),
        "modules": modules,
        "module_directories_without_catalog_owner": unowned,
        "top_level_tests": len(tests),
        "top_level_tools": len(tools),
        "test_name_groups": prefixes(tests, limit),
        "tool_name_groups": prefixes(tools, limit),
        "possible_backup_files": backup_files,
        "notes": [
            "File counts are organizational indicators, not duplicate-implementation findings.",
            "This report is read-only and does not validate compile, ABI or runtime behavior.",
            "Refer to tools/verify_architecture.py for canonical structural validation.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="Machine-readable inventory")
    parser.add_argument("--limit", type=int, default=15, help="Maximum prefix groups")
    parser.add_argument("--module", metavar="ID", help="Locate one module using the owner catalog")
    args = parser.parse_args()
    report = inventory(max(1, args.limit))
    if args.module:
        matches = [m for m in report["modules"] if m["id"] == args.module]
        if not matches:
            parser.error("unknown module ID: " + args.module)
        module = matches[0]
        catalog_entry = next(
            entry for entry in json.loads(CATALOG.read_text(encoding="utf-8"))["modules"]
            if entry["id"] == args.module
        )
        details = {
            **module,
            "source_path": (Path(report["source_root"]) / module["directory"]).as_posix(),
            "contract": catalog_entry.get("contract"),
            "capability": catalog_entry.get("capability"),
            "role": catalog_entry.get("role"),
        }
        if args.json:
            print(json.dumps(details, indent=2, ensure_ascii=False))
        else:
            for key, value in details.items():
                print(f"{key}: {value}")
        return 0
    if args.json:
        print(json.dumps(report, indent=2, ensure_ascii=False))
    else:
        print("NorthStarCpp WORKSPACE INVENTORY (read-only)")
        print("Catalog modules:", report["catalog_modules"])
        print("Top-level files: tests =", report["top_level_tests"],
              "; tools =", report["top_level_tools"])
        print("Uncataloged module directories:",
              ", ".join(report["module_directories_without_catalog_owner"]) or "none")
        print("Dense module source trees:")
        for item in sorted(report["modules"], key=lambda v: v["source_files"], reverse=True)[:15]:
            print("  %-20s %5d  %s" % (item["id"], item["source_files"], item["directory"]))
        for label, key in (("TEST PREFIXES", "test_name_groups"),
                           ("TOOL PREFIXES", "tool_name_groups")):
            print(label + ": " +
                  ", ".join(f"{name}={qty}" for name, qty in report[key].items()))
        print("Possible sidecar backups in tools/tests:",
              len(report["possible_backup_files"]))
        print("Details: python tools/workspace_audit.py --json")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
