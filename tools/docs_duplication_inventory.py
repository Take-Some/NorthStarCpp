#!/usr/bin/env python3
"""Read-only documentation and recovery-backup duplication inventory.

Produces out/qa/documentation/duplication_inventory.json. Never deletes,
renames, or archives working sources. The Suite connector policy may forbid
deletion; this utility deliberately cannot bypass it.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / "out/qa/documentation/duplication_inventory.json"
SEARCH_ROOTS = ["docs", "tests", "tools", "engine/northstarcpp/modules", "Projects"]


def fingerprint(path: Path) -> str:
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


def inventory():
    docs = sorted((ROOT / "docs").rglob("*.md"))
    documents_by_hash = defaultdict(list)
    for file in docs:
        documents_by_hash[fingerprint(file)].append(file.relative_to(ROOT).as_posix())
    exact_groups = [sorted(group) for group in documents_by_hash.values()
                    if len(group) > 1]
    backups = sorted({path for basedir in SEARCH_ROOTS
                      for path in (ROOT / basedir).rglob("*")
                      if path.is_file() and
                      (".bak-" in path.name or path.suffix in {".bak", ".orig", ".old"})})
    byroot = Counter()
    hashes = defaultdict(list)
    matches_active, missing_active = [], []
    total_bytes = 0
    backup_files = []
    for file in backups:
        relative = file.relative_to(ROOT).as_posix()
        byroot[file.parts[len(ROOT.parts)]] += 1
        total_bytes += file.stat().st_size
        digest = fingerprint(file)
        hashes[digest].append(relative)
        backup_files.append({"path": relative, "sha256": digest,
                             "size_bytes": file.stat().st_size})
        name = file.name
        if ".bak-" in name:
            candidate = file.with_name(name.split(".bak-", 1)[0])
            if candidate.is_file():
                if fingerprint(candidate) == digest:
                    matches_active.append(relative)
            else:
                missing_active.append(relative)
    duplicates = [sorted(v) for v in hashes.values() if len(v)>1]
    return {
        "scope": "Repository-owned docs; recovery copies in engine/docs/tests/tools/Projects",
        "markdown_count": len(docs),
        "exact_markdown_duplicate_groups": sorted(exact_groups),
        "backup_count": len(backups),
        "backup_bytes": total_bytes,
        "backup_files": backup_files,
        "backup_by_root": dict(sorted(byroot.items())),
        "identical_backup_groups": sorted(duplicates),
        "redundant_backup_extra_copies": sum(len(v)-1 for v in duplicates),
        "backups_identical_to_active": sorted(matches_active),
        "backups_with_missing_active_source": sorted(missing_active),
        "action": "Inventory only; no automatic deletion/move of recovery snapshots"
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--check", action="store_true",
                        help="fail only for exact duplicate live docs, not backups")
    args = parser.parse_args()
    data = inventory()
    REPORT.parent.mkdir(parents=True, exist_ok=True)
    REPORT.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n",
                      encoding="utf8")
    if args.json:
        print(json.dumps(data, ensure_ascii=False, indent=2))
    else:
        print(f"Live docs: {data['markdown_count']}; "
              f"exact duplicate groups: {len(data['exact_markdown_duplicate_groups'])}")
        print(f"Recovery backups: {data['backup_count']}, "
              f"{data['backup_bytes']} bytes")
        print(f"Exact redundant backup extras: "
              f"{data['redundant_backup_extra_copies']}; "
              f"backups identical to active: "
              f"{len(data['backups_identical_to_active'])}; "
              f"missing active: "
              f"{len(data['backups_with_missing_active_source'])}")
        print("Detailed inventory:", REPORT.relative_to(ROOT).as_posix())
    return 1 if args.check and data["exact_markdown_duplicate_groups"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
