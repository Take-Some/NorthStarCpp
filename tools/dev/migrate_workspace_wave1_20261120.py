#!/usr/bin/env python3
"""One-time, reversible-on-error workspace wave 1. Never touches build outputs.

Usage:
  python tools/dev/migrate_workspace_wave1_20261120.py --apply
  python tools/dev/migrate_workspace_wave1_20261120.py --check
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
MOVES = (
    ("tests/material_functions_smoke.cpp", "tests/materials/material_functions_smoke.cpp"),
    ("tests/material_graph_typed_smoke.cpp", "tests/materials/material_graph_typed_smoke.cpp"),
    ("tests/material_graph_hlsl_smoke.cpp", "tests/materials/material_graph_hlsl_smoke.cpp"),
    ("tools/check_english_text.py", "tools/qa/check_english_text.py"),
    ("tools/check_ui_hlsl.py", "tools/qa/check_ui_hlsl.py"),
    ("tools/verify_nac_import.py", "tools/qa/verify_nac_import.py"),
    ("engine/northstarcpp/modules/editor/qt_asset_card_delegate.cpp",
     "engine/northstarcpp/modules/editor/content_browser/qt_asset_card_delegate.cpp"),
    ("engine/northstarcpp/modules/editor/qt_asset_card_delegate.hpp",
     "engine/northstarcpp/modules/editor/content_browser/qt_asset_card_delegate.hpp"),
)
CMAKE = ROOT / "engine/northstarcpp/CMakeLists.txt"
SOURCE = ROOT / "engine/northstarcpp/modules/editor"
HEADER_OLD = '#include "qt_asset_card_delegate.hpp"'
HEADER_NEW = '#include "content_browser/qt_asset_card_delegate.hpp"'
# Preserve sibling include inside relocated implementation.
SOURCE_OWN_CPP = SOURCE / "content_browser/qt_asset_card_delegate.cpp"
TEST_RENAMES = tuple((old, new) for old, new in MOVES if old.startswith("tests/"))
EDITOR_RENAMES = tuple((old, new) for old, new in MOVES if old.startswith("engine/"))
REPLACEMENTS = TEST_RENAMES + tuple(
    (old.removeprefix("engine/northstarcpp/"),
     new.removeprefix("engine/northstarcpp/"))
    for old, new in EDITOR_RENAMES
)


def git(*args: str) -> str:
    process = subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=True)
    return process.stdout.strip()


def source_consumers() -> list[Path]:
    return sorted(
        f for f in SOURCE.rglob("*")
        if f.is_file() and f != SOURCE_OWN_CPP and f.suffix.lower() in {".cpp", ".hpp", ".h", ".inc"}
    )


def check() -> dict:
    failures = []
    for old, new in MOVES:
        if (ROOT / old).exists():
            failures.append("Old path remains: " + old)
        if not (ROOT / new).is_file():
            failures.append("New path absent: " + new)
    cmake = CMAKE.read_text(encoding="utf-8")
    for old, new in REPLACEMENTS:
        if old in cmake:
            failures.append("Old CMake source path: " + old)
        if new not in cmake:
            failures.append("CMake registration missing: " + new)
    stale = [
        p.relative_to(ROOT).as_posix() for p in source_consumers()
        if HEADER_OLD in p.read_text(encoding="utf-8", errors="replace")
    ]
    if stale:
        failures.append("Old header includes: " + ", ".join(stale))
    for name in ("check_english_text.py", "check_ui_hlsl.py"):
        txt = (ROOT / "tools" / "qa" / name).read_text(encoding="utf-8")
        if "parents[2]" not in txt:
            failures.append("Tool repository root not adapted: " + name)
    return {"result": "PASS" if not failures else "FAIL",
            "moved_files": len(MOVES), "failures": failures}


def apply() -> dict:
    for old, new in MOVES:
        src, dst = ROOT / old, ROOT / new
        if not src.is_file() or dst.exists():
            raise RuntimeError(f"Expected source only: {old} -> {new}")
        if not git("ls-files", "--", old):
            raise RuntimeError("Refusing to move untracked original: " + old)
        if git("status", "--porcelain", "--", old):
            raise RuntimeError("Refusing to move existing modified source: " + old)
    cmake = CMAKE.read_text(encoding="utf-8")
    for old, new in REPLACEMENTS:
        if cmake.count(old) != 1:
            raise RuntimeError(f"Expected unique CMake reference for {old}: {cmake.count(old)}")
    for name, token in (
        ("check_english_text.py", "ROOT = Path(__file__).resolve().parents[1]"),
        ("check_ui_hlsl.py", "root = Path(__file__).resolve().parents[1]"),
    ):
        path = ROOT / "tools" / name
        if path.read_text(encoding="utf-8").count(token) != 1:
            raise RuntimeError("Unrecognized tool root declaration: " + name)

    moved: list[tuple[Path, Path]] = []
    edits: dict[Path, bytes] = {}
    created: set[Path] = set()
    try:
        for old, new in MOVES:
            src, dst = ROOT / old, ROOT / new
            if not dst.parent.exists():
                dst.parent.mkdir(parents=True)
                created.add(dst.parent)
            src.rename(dst)
            moved.append((src, dst))

        new_cmake = cmake
        for old, new in REPLACEMENTS:
            new_cmake = new_cmake.replace(old, new)
        edits[CMAKE] = CMAKE.read_bytes()
        CMAKE.write_text(new_cmake, encoding="utf-8", newline="")

        for name in ("check_english_text.py", "check_ui_hlsl.py"):
            path = ROOT / "tools" / "qa" / name
            original = path.read_text(encoding="utf-8")
            replacement = original.replace("Path(__file__).resolve().parents[1]",
                                           "Path(__file__).resolve().parents[2]", 1)
            edits[path] = path.read_bytes()
            path.write_text(replacement, encoding="utf-8", newline="")

        for path in source_consumers():
            source = path.read_text(encoding="utf-8", errors="replace")
            if HEADER_OLD in source:
                edits[path] = path.read_bytes()
                path.write_text(source.replace(HEADER_OLD, HEADER_NEW),
                                encoding="utf-8", newline="")

        report = check()
        if report["result"] != "PASS":
            raise RuntimeError("Post-move verification failed: " + repr(report["failures"]))
        return report
    except Exception:
        for path, data in edits.items():
            path.write_bytes(data)
        for src, dst in reversed(moved):
            dst.rename(src)
        for directory in sorted(created, key=lambda p: len(p.parts), reverse=True):
            if directory.exists() and not any(directory.iterdir()):
                directory.rmdir()
        raise


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_mutually_exclusive_group(required=True)
    commands.add_argument("--apply", action="store_true")
    commands.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = apply() if args.apply else check()
    except Exception as exc:
        report = {"result": "FAIL", "failures": [str(exc)]}
    print(json.dumps(report, indent=2, ensure_ascii=False))
    return 0 if report["result"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
