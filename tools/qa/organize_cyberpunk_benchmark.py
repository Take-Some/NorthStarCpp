"""Non-destructive cleanup of CyberpunkRendererBenchmark diagnostic artifacts.

Keeps NEF8 scenes, imported source files, editable manifests, and runtime
assets in place. Only relocates known generated reports and logs.
Run: python tools/qa/organize_cyberpunk_benchmark.py --apply
Undo: python tools/qa/organize_cyberpunk_benchmark.py --restore
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / "Projects" / "CyberpunkRendererBenchmark"
ARCHIVE = ROOT / "qa" / "legacy"
INDEX = ARCHIVE / "relocation_manifest.json"
REQUIRED = (
    "official_benchmark.nscn",
    "northstarcpp.project.json",
    "assets/scripts/main.js",
    "assets/ui/benchmark_hud.nui",
    "assets/cinematics/cp77_official_benchmark.camera-cutscene.json",
    "official_benchmark_manifest.json",
)

def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def category(name: str) -> str | None:
    lower = name.lower()
    # Generated reference snapshots are retained for reproducibility, but
    # should not crowd the active project root or Content Browser.
    if lower.startswith("official_benchmark_") and (
        "_verified." in lower or "_before_" in lower
    ) and lower.endswith((".nscn", ".json")):
        return "scene_history"
    if lower.startswith("profile_cp77_") and lower.endswith(".json"):
        return "profiles"
    if lower.endswith(".pid"):
        return "process"
    if lower.endswith((".log", ".err")) or lower.endswith(
        ("_stderr.txt", "_stdout.txt")
    ):
        return "logs"
    return None

def current_index() -> list[dict]:
    if not INDEX.exists():
        return []
    value = json.loads(INDEX.read_text(encoding="utf-8"))
    if value.get("schema") != 1 or not isinstance(value.get("files"), list):
        raise ValueError("Invalid archive index")
    return value["files"]

def write_index(rows: list[dict]) -> None:
    INDEX.parent.mkdir(parents=True, exist_ok=True)
    temp = INDEX.with_suffix(".tmp")
    temp.write_text(json.dumps({"schema": 1, "files": rows}, indent=2) + "\n",
                    encoding="utf-8")
    os.replace(temp, INDEX)

def check_required() -> None:
    missing = [name for name in REQUIRED if not (ROOT / name).is_file()]
    if missing:
        raise FileNotFoundError("Runtime files missing: " + ", ".join(missing))
    project = json.loads((ROOT / "northstarcpp.project.json").read_text(encoding="utf-8"))
    if project["startup_scene"] != "official_benchmark.nscn":
        raise RuntimeError("Canonical benchmark startup scene changed")

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--apply", action="store_true")
    action.add_argument("--restore", action="store_true")
    action.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    check_required()
    rows = current_index()
    if args.restore:
        count = 0
        for row in reversed(rows):
            src = ROOT / row["archive"]
            target = ROOT / row["original"]
            if not src.is_file() or digest(src) != row["sha256"]:
                raise RuntimeError("Archive missing or modified: " + str(src))
            if target.exists():
                raise FileExistsError(target)
            target.parent.mkdir(parents=True, exist_ok=True)
            os.replace(src, target)
            count += 1
        write_index([])
        print(json.dumps({"restored": count, "verified_scene": True}))
        return 0
    for row in rows:
        archive = ROOT / row["archive"]
        if not archive.is_file() or digest(archive) != row["sha256"]:
            raise RuntimeError("Archived diagnostics checksum mismatch: " + str(archive))
    candidates = [
        (path, category(path.name))
        for path in sorted(ROOT.iterdir(), key=lambda p: p.name.lower())
        if path.is_file() and not path.is_symlink() and category(path.name)
    ]
    if args.verify:
        print(json.dumps({"archived": len(rows), "pending": len(candidates),
                          "scene_ok": True}))
        return 0
    if not args.apply:
        print(json.dumps({"dry_run": True, "eligible": len(candidates),
                          "bytes": sum(p.stat().st_size for p, _ in candidates),
                          "scene_ok": True}))
        return 0
    for path, group in candidates:
        target = ARCHIVE / group / path.name
        if target.exists():
            raise FileExistsError(target)
        target.parent.mkdir(parents=True, exist_ok=True)
        row = {"original": path.relative_to(ROOT).as_posix(),
               "archive": target.relative_to(ROOT).as_posix(),
               "size_bytes": path.stat().st_size,
               "sha256": digest(path)}
        os.replace(path, target)
        rows.append(row)
        write_index(rows)
    check_required()
    print(json.dumps({"archived": len(rows), "bytes": sum(x["size_bytes"] for x in rows),
                      "scene_ok": True, "restorable": True}))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
