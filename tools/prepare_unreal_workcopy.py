#!/usr/bin/env python3
"""Prepare isolated UE5 work copy for export compatibility testing.

The original C++ / UE package project remains unmodified. The work copy
is deliberately outside the native NorthStar assets directory so those
binary packages never reach the NorthStar VFS or shipping cook.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import shutil

IGNORE = {"Binaries","Intermediate","DerivedDataCache","Saved",".git",".vs","__pycache__"}
MAX_BYTES = 2 * 1024 * 1024 * 1024


def copy_project(source: Path, destination: Path, engine: str = "5.8") -> dict:
    source, destination = source.resolve(), destination.resolve()
    if destination.exists():
        raise FileExistsError("Refusing to overwrite existing work copy: " + str(destination))
    if source == destination or destination in source.parents or source in destination.parents:
        raise ValueError("Work copy must be outside the source project")
    files = []
    total = 0
    for p in sorted(source.rglob("*")):
        relative = p.relative_to(source)
        if any(part in IGNORE for part in relative.parts):
            continue
        if p.is_symlink() or p.is_junction():
            raise ValueError("Redirected file in UE source: " + str(p))
        if not p.is_file():
            continue
        total += p.stat().st_size
        if total > MAX_BYTES:
            raise ValueError("Source exceeds work-copy safety limit")
        files.append(relative)
    destination.mkdir(parents=True)
    for relative in files:
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source / relative, target)
    projects = list(destination.glob("*.uproject"))
    if len(projects) != 1:
        raise ValueError("Work copy must contain exactly one .uproject")
    path = projects[0]
    current = json.loads(path.read_text(encoding="utf-8-sig"))
    original_version = current.get("EngineAssociation", "")
    current["EngineAssociation"] = str(engine)
    plugins = list(current.get("Plugins", []))
    if not any(x.get("Name")=="PythonScriptPlugin" for x in plugins):
        plugins.append({"Name":"PythonScriptPlugin","Enabled":True})
    else:
        for plugin in plugins:
            if plugin.get("Name")=="PythonScriptPlugin":
                plugin["Enabled"] = True
    current["Plugins"] = plugins
    path.write_text(json.dumps(current,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    report = {
        "schema":"northstar.unreal_compatibility_probe.v1",
        "source_project":str(source),
        "disposable_copy":str(destination),
        "source_engine":original_version,
        "test_engine":engine,
        "copied_files":len(files),
        "copied_bytes":total,
        "do_not_use_as_shipping_content":True,
        "status":"copy_prepared_not_yet_tested"
    }
    meta = destination.parent / (destination.name + ".workcopy_report.json")
    meta.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    return report


if __name__ == "__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source",required=True,type=Path)
    ap.add_argument("--destination",required=True,type=Path)
    ap.add_argument("--engine",default="5.8")
    args=ap.parse_args()
    print(json.dumps(copy_project(args.source,args.destination,args.engine),indent=2))
