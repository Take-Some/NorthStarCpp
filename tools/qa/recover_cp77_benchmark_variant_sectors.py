#!/usr/bin/env python3
"""Recover RED4 benchmark-variant L0 sectors from the original world index.

Read-only game archives. Higher-level HLOD sectors are audited but NOT merged
into the L0 source scene: importing both would double-draw the same structures.
"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64

PROJECT = ROOT.parent / "Projects/CyberpunkRendererBenchmark"
WORLD_INDEX = (ROOT / "out/qa/cp77_opt_round6/world_marker_probe/raw/base/worlds/"
               "03_night_city/_compiled/default/blocks/all.streamingblock.json")
DESTINATION = PROJECT / "benchmark_elcoyote_sectors"
REPORT_DIR = ROOT / "out/qa/cp77_opt_round7"
STAGING = REPORT_DIR / "recovered_sectors"
CLI = ROOT / "out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET = ROOT / "out/tools/dotnet"
GAME = Path(r"C:\Games\Cyberpunk 2077")
ARCHIVES = ("basegame_3_nightcity.archive", "basegame_4_gamedata.archive",
            "basegame_4_appearance.archive")

def inventory() -> dict:
    world = json.loads(WORLD_INDEX.read_text(encoding="utf8"))["Data"]["RootChunk"]
    entries = []
    for descriptor in world["descriptors"]:
        variants = descriptor.get("variants") or []
        if not any(v.get("name", {}).get("$value") == "benchmark" for v in variants):
            continue
        ref = descriptor["data"]["DepotPath"]["$value"]
        box = descriptor.get("streamingBox") or {}
        level = int(descriptor.get("level", 0))
        # Sector suffix is the authoritative spatial LOD tier.
        filename = Path(ref).name
        tier = int(filename.removesuffix(".streamingsector").split("_")[-1])
        path = DESTINATION / Path(ref).with_suffix(".streamingsector.json")
        entries.append({
            "depot_path": ref, "level": level, "tier": tier,
            "category": descriptor.get("category"), "present": path.is_file(),
            "bounds": {side: [box.get(side, {}).get(k) for k in "XYZ"]
                       for side in ("Min", "Max")},
            "variant_count": len(variants),
        })
    return {"schema": "northstar.cp77.benchmark-variant-sector-recovery.v1",
            "world_index": str(WORLD_INDEX.relative_to(ROOT)),
            "source": "original RED4 worldStreamingBlock descriptors",
            "benchmark_variants": entries}

def recover(timeout: int) -> dict:
    if not CLI.is_file():
        raise FileNotFoundError(CLI)
    result = inventory()
    missing = [v for v in result["benchmark_variants"]
               if v["tier"] == 0 and not v["present"]]
    if not missing:
        result["status"] = "already_present"
        return result
    STAGING.mkdir(parents=True, exist_ok=True)
    hashlist = REPORT_DIR / "missing_benchmark_l0_sector_hashes.txt"
    hashlist.write_text("\n".join(str(fnv1a64(v["depot_path"])) for v in missing) + "\n",
                        encoding="ascii")
    env = os.environ.copy()
    env["DOTNET_ROOT"] = env["DOTNET_ROOT_X64"] = str(DOTNET)
    runs = []
    for archive in ARCHIVES:
        file = GAME / "archive/pc/content" / archive
        if not file.is_file():
            continue
        cmd = [str(CLI), "unbundle", "-p", str(file), "-o", str(STAGING),
               "--hash", str(hashlist), "-v", "Quiet"]
        run = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True,
                             text=True, encoding="utf8", errors="replace", timeout=timeout)
        runs.append({"archive": archive, "returncode": run.returncode,
                     "stderr": run.stderr[-400:]})
        if all((STAGING / Path(v["depot_path"])).is_file() for v in missing):
            break
    found = [v for v in missing if (STAGING / Path(v["depot_path"])).is_file()]
    if found:
        run = subprocess.run([str(CLI), "convert", "s", str(STAGING), "-r",
                              r"\.streamingsector$", "-v", "Quiet"],
                             cwd=ROOT, env=env, capture_output=True,
                             text=True, encoding="utf8", errors="replace", timeout=timeout)
        runs.append({"archive": "convert", "returncode": run.returncode,
                     "stderr": run.stderr[-400:]})
    imported = []
    for entry in missing:
        source = STAGING / Path(entry["depot_path"]).with_suffix(".streamingsector.json")
        if not source.is_file():
            continue
        chunk = json.loads(source.read_text(encoding="utf8"))["Data"]["RootChunk"]
        if chunk.get("$type") != "worldStreamingSector":
            raise ValueError(f"Unexpected source sector type: {source}")
        if not isinstance(chunk.get("nodes"), list) or not isinstance(
                chunk.get("nodeData", {}).get("Data"), list):
            raise ValueError(f"Incomplete source sector nodeData: {source}")
        dest = DESTINATION / Path(entry["depot_path"]).with_suffix(".streamingsector.json")
        if dest.exists():
            raise FileExistsError(f"Refusing to overwrite existing source: {dest}")
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dest)
        imported.append({"depot_path": entry["depot_path"],
                         "node_definitions": len(chunk["nodes"]),
                         "node_placements": len(chunk["nodeData"]["Data"]),
                         "json_bytes": dest.stat().st_size})
    result["extracted_l0"] = imported
    result["commands"] = runs
    result["status"] = "complete" if len(imported) == len(missing) else "partial"
    result["missing_l0_after"] = [v["depot_path"] for v in missing
                                 if not (DESTINATION / Path(v["depot_path"]).with_suffix(
                                     ".streamingsector.json")).is_file()]
    return result

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply", action="store_true", help="Extract missing L0 sectors")
    ap.add_argument("--timeout", type=int, default=180)
    args = ap.parse_args()
    result = recover(args.timeout) if args.apply else inventory()
    if not args.apply:
        result["status"] = "dry_run"
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    output = REPORT_DIR / "benchmark_variant_sector_recovery.json"
    output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n",
                      encoding="utf8")
    rows = result["benchmark_variants"]
    print(json.dumps({"status": result["status"], "variants": len(rows),
                      "l0": sum(v["tier"] == 0 for v in rows),
                      "missing_l0": [v["depot_path"] for v in rows
                                     if v["tier"] == 0 and not v["present"]],
                      "recovered": result.get("extracted_l0", []),
                      "report": str(output)}, ensure_ascii=False, indent=2))
    return 0 if result["status"] not in ("partial",) else 2

if __name__ == "__main__":
    raise SystemExit(main())
