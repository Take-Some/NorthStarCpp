"""Retire the unused Bullet provider without deleting user-owned sources.

Run: python tools/dev/retire_bullet_legacy.py --apply
Writes backups to out/legacy-retirement-backups before changing tracked files.
The check mode is non-mutating and reports pending edits.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import shutil
import sys
from datetime import datetime

ROOT = Path(__file__).resolve().parents[2]
changes: dict[str, str] = {}
counts: dict[str, int] = {}


def load(path: str) -> str:
    if path not in changes:
        with (ROOT / path).open("r", encoding="utf-8", newline="") as stream:
            changes[path] = stream.read().replace("\r\n", "\n")
    return changes[path]


def edit(path: str, old: str, new: str = "", count: int = 1) -> None:
    source = load(path)
    actual = source.count(old)
    if actual != count:
        raise RuntimeError(f"{path}: expected {count} exact matches, found {actual}: {old[:75]!r}")
    changes[path] = source.replace(old, new)
    counts[path] = counts.get(path, 0) + 1


def regex_edit(path: str, pattern: str, replacement: str = "", count: int = 1) -> None:
    source = load(path)
    updated, actual = re.subn(pattern, replacement, source, flags=re.M | re.S)
    if actual != count:
        raise RuntimeError(f"{path}: expected {count} matches, found {actual}: {pattern[:75]!r}")
    changes[path] = updated
    counts[path] = counts.get(path, 0) + 1


def migrate() -> None:
    cm = "engine/northstarcpp/CMakeLists.txt"
    regex_edit(cm, r"^function\(northstarcpp_add_bullet\)\n.*?^endfunction\(\)\n\n")
    edit(cm, '# Bullet sources are retained; the provider is disabled for normal builds.\nset(NORTHSTARCPP_BUILD_BULLET_PROVIDER OFF) # Deprecated provider; Jolt is required.\n',
         "# Retired Bullet support: Jolt is the only supported physics provider.\n")
    regex_edit(cm, r"^([ \t]*)if\(NORTHSTARCPP_BUILD_BULLET_PROVIDER\)\n.*?^\1endif\(\)\n", count=8)
    regex_edit(cm, r"^([ \t]*)if\(NORTHSTARCPP_BUILD_BULLET_PROVIDER AND\n.*?^\1endif\(\)\n", count=1)
    edit(cm, "set(northstarcpp_physics_provider_targets northstarcpp_physics_jolt)\nset(northstarcpp_physics_provider_names jolt)\n",
         "set(northstarcpp_physics_provider_targets northstarcpp_physics_jolt)\nset(northstarcpp_physics_provider_names jolt)\n")

    edit("CMakeLists.txt",
         '    install(FILES "${NORTHSTARCPP_VENDOR_SOURCE_DIR}/bullet-3.25/LICENSE.txt"\n'
         '        DESTINATION licenses RENAME bullet.txt COMPONENT Licenses)\n')
    cat = "architecture/module_catalog.json"
    regex_edit(cat, r'^    \{\n      "id": "physics_bullet",\n.*?^    \},\n')

    manager = "engine/northstarcpp/modules/project_manager/manager_browser.cpp"
    edit(manager, '        SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Bullet"));\n')
    edit(manager, '        int idx=static_cast<int>(SendMessageW(GetDlgItem(hwnd_,id_physics),CB_GETCURSEL,0,0));\n'
                  '        start_project(*p,editor,idx==1?L"jolt":L"bullet");\n',
                  '        start_project(*p,editor,L"jolt");\n')
    qt = "engine/northstarcpp/modules/project_manager/qt_project_browser.cpp"
    edit(qt, '            auto physicsCount=std::count_if(providerChoices_.begin(),providerChoices_.end(),\n'
             '                [](auto const& c){return c.capability=="engine.physics";});\n')
    edit(qt, '            if(fs::is_regular_file(ns::executable_directory()/"physics_bullet.dll") &&\n'
             '               fs::is_regular_file(ns::executable_directory()/"physics_jolt.dll") &&\n'
             '               physicsCount<2)return 35;\n')

    edit("tools/dev/launcher.py", 'if provider not in {"bullet", "jolt"}:', 'if provider != "jolt":')
    edit("tools/dev/launcher.py", 'choices=["bullet", "jolt"]', 'choices=["jolt"]')
    edit("tools/dev/cli.py", 'choices=("bullet", "jolt")', 'choices=("jolt",)')
    edit("tools/build_game.py", 'choices=("bullet", "jolt")', 'choices=("jolt",)')
    edit("tools/verify_architecture.py", '    "sdk/vendor/sources/bullet-3.25",\n')
    edit("tools/verify_fps_release.py", '    "northstarcpp_exploration_bullet",\n')
    edit("tools/build_dist.py", 'bullet.txt (zlib), ')
    edit("tools/organize_engine_layout.py",
         '    (ENGINE / "plugins/physics/bullet.cpp", ENGINE / "modules/physics/bullet/bullet.cpp"),\n')
    # Historic migrations are retained separately for provenance; not run by the active build.

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    migrate()
    print(f"Validated {sum(counts.values())} guarded edits across {len(counts)} files")
    if not args.apply:
        for name, edits in counts.items():
            print(f"  {name}: {edits}")
        print("Dry run only; use --apply to write changes.")
        return 0
    backup_root = ROOT / "out" / "legacy-retirement-backups" / datetime.now().strftime("%Y%m%d-%H%M%S")
    for rel, updated in changes.items():
        original = ROOT / rel
        with original.open("r", encoding="utf-8", newline="") as stream:
            previous = stream.read()
        newline = "\r\n" if "\r\n" in previous else "\n"
        if updated == previous.replace("\r\n", "\n"):
            continue
        backup = backup_root / rel
        backup.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(original, backup)
        with original.open("w", encoding="utf-8", newline="") as stream:
            stream.write(updated.replace("\n", newline))
        print(f"Updated {rel}")
    print(f"Original files backed up under {backup_root}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        sys.exit(2)
