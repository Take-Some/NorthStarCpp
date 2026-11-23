"""Conservative NorthStar native-source liveness inventory.

A .cpp missing from a compile database is NOT necessarily unused: it can belong
to an optional target, platform, shader tool, generated build, or include-only
translation unit. Report candidates; never delete files automatically.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
MODULES = ROOT / "engine/northstarcpp/modules"
BUILD = ROOT / "out/build/compile_commands.json"
CM = (ROOT / "CMakeLists.txt", ROOT / "engine/northstarcpp/CMakeLists.txt")
EXTENSIONS = {".c", ".cc", ".cpp", ".cxx"}
# This explicitly retired module is intentionally kept on disk as inert source
# until deletion permission and a migration-backup policy are available.
RETIRED = {"physics/bullet"}


def relative(path: Path) -> str:
    return path.relative_to(ROOT).as_posix()


def file_list() -> list[Path]:
    return sorted(
        (p for p in MODULES.rglob("*")
         if p.is_file() and p.suffix.lower() in EXTENSIONS
         and ".bak-" not in p.name and not p.name.endswith(".old")),
        key=lambda p: p.as_posix().lower(),
    )


def compile_db(path: Path) -> tuple[set[Path], str]:
    if not path.is_file():
        return set(), "missing"
    try:
        entries = json.loads(path.read_text(encoding="utf-8"))
        compiled: set[Path] = set()
        for item in entries:
            source = Path(item["file"])
            if not source.is_absolute():
                source = Path(item["directory"]) / source
            compiled.add(source.resolve())
        age = "stale" if path.stat().st_mtime < max(p.stat().st_mtime for p in CM) else "current"
        return compiled, age
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise ValueError(f"Malformed compile database {path}: {error}") from error


def declared_sources(sources: list[Path]) -> set[Path]:
    # An exact source-relative path takes priority. A basename match is
    # accepted ONLY if unique in module tree; never infer a deletion from it.
    text = "\n".join(p.read_text(encoding="utf-8", errors="replace").replace("\\", "/") for p in CM)
    names = Counter(p.name for p in sources)
    found: set[Path] = set()
    for path in sources:
        rel = path.relative_to(MODULES).as_posix()
        if "modules/" + rel in text or (names[path.name] == 1 and path.name in text):
            found.add(path.resolve())
    return found


def included_source_files(owners: list[Path], sources: list[Path]) -> set[Path]:
    # Some .cpp files deliberately join a single translation unit. Treat these
    # as used, not as independent CMake compile sources.
    names = defaultdict(list)
    for path in sources:
        names[path.name].append(path.resolve())
    included = set()
    for owner in owners:
        try:
            data = owner.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for name in re.findall(r'^\s*#\s*include\s*"([^"]+\.(?:c|cc|cpp|cxx))"', data, re.M):
            target = (owner.parent / name).resolve()
            if target.is_file():
                included.add(target)
            elif len(names[Path(name).name]) == 1:
                included.add(names[Path(name).name][0])
    return included


def retired_build_errors() -> list[str]:
    active_files = [
        *CM,
        ROOT / "tools/dev/launcher.py",
        ROOT / "tools/dev/cli.py",
        ROOT / "tools/build_game.py",
        ROOT / "architecture/module_catalog.json",
        ROOT / "engine/northstarcpp/modules/project_manager/manager_browser.cpp",
        ROOT / "engine/northstarcpp/modules/project_manager/qt_project_browser.cpp",
    ]
    forbidden = ("NORTHSTARCPP_BUILD_BULLET_PROVIDER", "northstarcpp_physics_bullet",
                 "modules/physics/bullet/bullet.cpp", "NORTHSTARCPP_PHYSICS_PROVIDER=bullet",
                 "physics_bullet.dll", 'choices=("bullet", "jolt")',
                 'choices=["bullet", "jolt"]')
    result = []
    for path in active_files:
        data = path.read_text(encoding="utf-8", errors="replace")
        for symbol in forbidden:
            if symbol in data:
                result.append(f"{relative(path)}: retired build reference: {symbol}")
    return result


def audit(database: Path) -> dict:
    sources = file_list()
    compiled, freshness = compile_db(database)
    configured = declared_sources(sources)
    included = included_source_files([p for p in sources if p.resolve() in compiled or p.resolve() in configured], sources)
    module_stats: dict[str, Counter] = defaultdict(Counter)
    candidates: list[str] = []
    retired: list[str] = []
    for path in sources:
        rel_mod = path.relative_to(MODULES).as_posix()
        mod = rel_mod.split("/", 1)[0]
        real = path.resolve()
        if any(rel_mod.startswith(name + "/") for name in RETIRED):
            classification = "retired_source"
            retired.append(relative(path))
        elif real in compiled:
            classification = "compiled"
        elif real in configured:
            classification = "declared_conditional"
        elif real in included:
            classification = "included_translation_unit"
        else:
            classification = "review_candidate"
            candidates.append(relative(path))
        module_stats[mod][classification] += 1
    return {
        "schema": 1,
        "compile_database": relative(database) if database.is_relative_to(ROOT) else str(database),
        "compile_database_freshness": freshness,
        "disclaimer": "review_candidate is not proof of dead code; validate dependencies and all build presets before removal",
        "source_count": len(sources),
        "by_status": dict(sorted(Counter(
            status for stats in module_stats.values() for status, n in stats.items() for _ in range(n)
        ).items())),
        "modules": {name: dict(sorted(counts.items())) for name, counts in sorted(module_stats.items())},
        "candidates": candidates,
        "retired": retired,
        "retired_build_errors": retired_build_errors(),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compile-db", type=Path, default=BUILD)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--fail-on-retired-build", action="store_true")
    args = parser.parse_args()
    result = audit(args.compile_db)
    payload = json.dumps(result, ensure_ascii=False, indent=2)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(payload + "\n", encoding="utf-8")
    if args.json:
        print(payload)
    else:
        print(f"Sources: {result['source_count']}; compile database: {result['compile_database_freshness']}")
        print(f"Status: {result['by_status']}")
        print("Review candidates by module (these are NOT confirmed dead):")
        for mod, stats in result["modules"].items():
            if stats.get("review_candidate"):
                print(f"  {mod}: {stats['review_candidate']}")
        for error in result["retired_build_errors"]:
            print("ERROR: " + error, file=sys.stderr)
    return 1 if args.fail_on_retired_build and result["retired_build_errors"] else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as error:
        print("ERROR: " + str(error), file=sys.stderr)
        sys.exit(2)
