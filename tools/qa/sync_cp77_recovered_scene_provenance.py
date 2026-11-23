#!/usr/bin/env python3
"""Synchronize CP77 benchmark provenance with actually placed native geometry.

Never silently equate source sector count with rendered visual completeness.
Fails if imported placements or lights cannot be matched to original RED4 rows.
"""
from __future__ import annotations
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools import create_cp77_official_benchmark as official
from tools.dev.cp77_instanced_sector import instanced_rows
from tools.dev.cp77_entity_visual_actors import actor_visual_rows
from tools.dev.scene_binary import read_nef8_scene_records,validate_nef8_scene
from tools.qa.merge_cp77_recovered_l0 import row_id,light_id
from tools.sync_cp77_benchmark_metadata import run as sync_metadata

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_opt_round7"

def audit(apply:bool)->dict:
    official.configure()
    manifest=json.loads(official.REPORT.read_text(encoding="utf8"))
    source_groups={
        "plain":official.source.instances(),
        "instanced":instanced_rows(official.SOURCE,official.RED_ORIGIN,official.RANGE),
        "actor":actor_visual_rows(official.SOURCE,official.RED_ORIGIN,official.RANGE),
    }
    plain=source_groups["plain"]
    packed,packed_issues=source_groups["instanced"]
    actors,actor_issues=source_groups["actor"]
    lights=official.source_lights()
    expected=Counter(row_id(r) for group in (plain,packed,actors) for r in group)
    placed=Counter(row_id(r) for r in manifest["placements"])
    missing=expected-placed
    terrain=Counter(row_id(r) for r in manifest['placements'] if r.get('node_type')=='red4TerrainCell' and r.get('source_terrain_cell'))
    unexpected=(placed-expected)-terrain
    missing_by_mesh=Counter()
    for group in (plain,packed,actors):
        for row in group:
            key=row_id(row)
            if missing[key]>0:
                missing_by_mesh[row["mesh"]]+=1
                missing[key]-=1
    existing_light=Counter(light_id(x) for x in manifest["lighting"]["source_lights"])
    source_light=Counter(light_id(x) for x in lights)
    records=read_nef8_scene_records(official.BENCH_SCENE.read_bytes())
    if len(records)!=manifest["native_scene_records"] or validate_nef8_scene(
            official.BENCH_SCENE.read_bytes())!=len(records):
        raise ValueError("NEF8 records do not match scene manifest")
    report={
        "schema":"northstar.cp77.source-placement-parity.v1",
        "source_l0_sectors":len(list(official.SOURCE.rglob("exterior_*_0_0.streamingsector.json"))),
        "source_all_sector_files":len(list(official.SOURCE.rglob("*.streamingsector.json"))),
        "source_placements":{"plain":len(plain),"instanced":len(packed),"actors":len(actors)},
        "expected_placements":sum(expected.values())+sum(terrain.values()),
        "source_terrain_cells":sum(terrain.values()),
        "native_placements":sum(placed.values()),
        "missing_placements":sum(missing_by_mesh.values()),
        "missing_original_meshes":dict(missing_by_mesh),
        "unexpected_native_placements":sum(unexpected.values()),
        "source_lights":len(lights),
        "native_lights":len(manifest["lighting"]["source_lights"]),
        "missing_lights":sum((source_light-existing_light).values()),
        "extra_lights":sum((existing_light-source_light).values()),
        "native_mesh_assets":len(manifest["assets"]),
        "scene_records":len(records),
        "source_marker_world_transform_verified":bool(manifest.get("world_marker_resolved")),
        "status":"SOURCE_PARITY" if not missing_by_mesh and not unexpected
                 and source_light==existing_light else "INCOMPLETE",
    }
    if unexpected or source_light!=existing_light:
        raise RuntimeError("Source provenance mismatch: "+json.dumps(report,ensure_ascii=False))
    if apply:
        backup=OUT/"before_provenance_sync"
        backup.mkdir(parents=True,exist_ok=True)
        shutil.copy2(official.REPORT,backup/"official_benchmark_manifest.json")
        manifest.update({
            "native_compatible_assets":len(manifest["assets"]),
            "native_mesh_instances":len(manifest["placements"]),
            "source_mesh_sections":sum(int(x["parts"]) for x in manifest["assets"].values()),
            "source_mesh_resources_selected":len({r["mesh"] for g in (plain,packed,actors) for r in g}),
            "source_sector_count":report["source_all_sector_files"],
            "sector_count":len(list(official.SOURCE.rglob("exterior_*.streamingsector.json"))),
            "sector_node_instances":sum(len(json.loads(p.read_text(encoding="utf8"))["Data"]["RootChunk"]["nodeData"]["Data"])
                 for p in official.SOURCE.rglob("exterior_*.streamingsector.json")),
            "original_world_instanced_transforms_in_range":len(packed),
            "original_world_instanced_unexported":len(packed)-manifest["native_world_instanced_mesh_instances"],
            "world_instancing_source_validation":packed_issues,
            "source_entity_actor_visual_components":len(actors),
            "source_entity_actor_unexported":len(actors)-manifest["native_entity_actor_mesh_instances"],
            "entity_actor_resolution_report":actor_issues,
            "native_scene_light_components":len(lights),
            "unexported_or_unsupported_geometry":{
                mesh:"Original RED4 mesh not yet extracted and converted"
                for mesh in missing_by_mesh},
        })
        restored=manifest.get("recovered_benchmark_variant_l0")
        if isinstance(restored,dict):
            restored["unresolved_after_native_restore"]=sum(missing_by_mesh.values())
            restored["native_mesh_assets_after_restore"]=len(manifest["assets"])
        official.REPORT.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",
                                   encoding="utf8")
        sync_metadata()
        report["status"]="SYNCED_INCOMPLETE" if missing_by_mesh else "SYNCED_SOURCE_PARITY"
    OUT.mkdir(parents=True,exist_ok=True)
    path=OUT/"source_placement_parity.json"
    path.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps(report,ensure_ascii=False,indent=2))
    return report

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    audit(args.apply)
