#!/usr/bin/env python3
"""Non-destructive merge of recovered original RED4 L0 sector placements.

Reuses already converted YDR assets and existing YMAT/YTD. Missing original
meshes are recorded as blockers, never replaced with invented geometry.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools import create_cp77_official_benchmark as benchmark
from tools.dev.cp77_instanced_sector import instanced_rows
from tools.dev.cp77_entity_visual_actors import actor_visual_rows
from tools.dev.scene_binary import read_nef8_scene_records, pack_listfile, validate_nef8_scene
from tools.sync_cp77_benchmark_metadata import run as sync_metadata

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_opt_round7"
SCENE=PROJECT/"official_benchmark.nscn"
MANIFEST=PROJECT/"official_benchmark_manifest.json"
RECOVERY=OUT/"benchmark_variant_sector_recovery.json"

def row_id(row:dict)->tuple:
    return (row.get("source_sector"),row.get("source_node_idx"),
            row.get("source_instance_idx"),row.get("instance_slot"),
            row.get("mesh"),tuple(row.get("source_position") or []))

def light_id(row:dict)->tuple:
    return (row.get("source_sector"),row.get("source_node_idx"),
            tuple(row.get("source_position") or []))

def plan(*,all_source_sectors=False,actor_only=False)->tuple[dict,dict,list,list,list]:
    if all_source_sectors:
        sectors={p.name.removesuffix(".json") for p in benchmark.SOURCE.rglob(
            "*.streamingsector.json")}
    else:
        recovered=json.loads(RECOVERY.read_text(encoding="utf8"))
        sectors={Path(x["depot_path"]).name for x in recovered.get("extracted_l0",[])}
        corridor=OUT/"camera_corridor_l0_coverage.json"
        if corridor.is_file():
            selected=json.loads(corridor.read_text(encoding="utf8"))
            sectors.update(Path(x["depot_path"]).name for x in selected.get("extracted_l0",[]))
    if not sectors:
        raise RuntimeError("No recovered L0 sectors in the source-provenance report")
    for name in sectors:
        if not any(benchmark.SOURCE.rglob(name+".json")):
            raise FileNotFoundError("Recovered source sector missing: "+name)
    benchmark.configure()
    doc=json.loads(MANIFEST.read_text(encoding="utf8"))
    records=read_nef8_scene_records(SCENE.read_bytes())
    if len(records)!=doc["native_scene_records"]:
        raise ValueError("Scene and manifest record counts disagree")
    if len(doc["placements"])!=doc["native_mesh_instances"]:
        raise ValueError("Scene and manifest placement counts disagree")
    known={row_id(x) for x in doc["placements"]}
    assets=doc["assets"]
    new=[]
    missing=Counter()
    counts=Counter()
    rows=benchmark.source.instances()
    packed,packed_issues=instanced_rows(benchmark.SOURCE,benchmark.RED_ORIGIN,benchmark.RANGE)
    actors,actor_issues=actor_visual_rows(benchmark.SOURCE,benchmark.RED_ORIGIN,benchmark.RANGE)
    groups=(("actor",actors),) if actor_only else (
        ("plain",rows),("instanced",packed),("actor",actors))
    for kind,collection in groups:
        for row in collection:
            if row["source_sector"] not in sectors or row_id(row) in known:
                continue
            known.add(row_id(row))
            if row["mesh"] not in assets:
                missing[row["mesh"]]+=1
                continue
            new.append((kind,row))
            counts[kind]+=1
    lights=benchmark.source_lights()
    existing_lights={light_id(x) for x in doc["lighting"]["source_lights"]}
    added_lights=[] if actor_only else [
        x for x in lights if x["source_sector"] in sectors
        and light_id(x) not in existing_lights]
    result={
        "schema":"northstar.cp77.recovered-l0-merge.v2",
        "source_recovered_sectors":sorted(sectors),
        "actor_only":bool(actor_only),
        "all_source_sectors":bool(all_source_sectors),
        "source_scene_sha256_before":hashlib.sha256(SCENE.read_bytes()).hexdigest(),
        "existing_placements":len(doc["placements"]),
        "new_placements_with_verified_native_meshes":len(new),
        "new_placements_by_kind":dict(counts),
        "new_lights":len(added_lights),
        "missing_source_mesh_assets":len(missing),
        "unresolved_placements":sum(missing.values()),
        "unresolved_source_meshes_ranked":missing.most_common(50),
        "native_scene_records_before":len(records),
        "status":"planned",
    }
    return result,doc,records,new,added_lights

def apply(result,doc,records,new,added_lights):
    backup=OUT/"before_merge"
    backup.mkdir(parents=True,exist_ok=True)
    for path in (SCENE,MANIFEST):
        target=backup/path.name
        if not target.exists():
            shutil.copy2(path,target)
    uid=max(i for _,i,_ in records)
    for kind,row in new:
        uid+=1
        name="CP77 recovered "+kind+" "+Path(row["mesh"]).stem[:28]+" "+str(uid)
        item=doc["assets"][row["mesh"]]
        records.append(benchmark.source.entity_at(name,uid,row,item["asset_path"]))
        doc["placements"].append({**row,"entity_id":uid,"native_asset":item["asset_path"]})
        key={"plain":"native_plain_mesh_instances",
             "instanced":"native_world_instanced_mesh_instances",
             "actor":"native_entity_actor_mesh_instances"}[kind]
        doc[key]+=1
    for row in added_lights:
        uid+=1
        records.extend(benchmark.scene_light(uid,row))
        doc["lighting"]["source_lights"].append(row)
    doc["native_mesh_instances"]=len(doc["placements"])
    doc["native_scene_light_components"]=len(doc["lighting"]["source_lights"])
    doc["native_scene_records"]=len(records)
    doc["source_sector_count"]=len(list(benchmark.SOURCE.rglob("*.streamingsector.json")))
    doc["sector_count"]=len(list(benchmark.SOURCE.rglob("exterior_*.streamingsector.json")))
    # These counts must describe actual imported geometry, not source promises.
    doc["original_world_instanced_transforms_in_range"]=max(
        doc.get("original_world_instanced_transforms_in_range",0),
        doc["native_world_instanced_mesh_instances"])
    doc["original_world_instanced_unexported"]=(
        doc["original_world_instanced_transforms_in_range"]-
        doc["native_world_instanced_mesh_instances"])
    missing={mesh:"Original mesh not yet converted to verified native YDR"
             for mesh,_ in result["unresolved_source_meshes_ranked"]}
    doc["unexported_or_unsupported_geometry"].update(missing)
    if result.get("actor_only"):
        doc["recovered_entity_visuals"]={
            "source":"decoded original .ent/.app actor appearances",
            "placed_visual_components":len(new),
            "new_source_meshes_missing":result["missing_source_mesh_assets"],
            "source_marker_registered":bool(doc.get("world_marker_resolved")),
        }
    else:
        doc["recovered_benchmark_variant_l0"]={
            "sectors":result["source_recovered_sectors"],
            "verified_native_placements_added":len(new),
            "lights_added":len(added_lights),
            "unresolved_source_meshes":result["missing_source_mesh_assets"],
            "unresolved_placements":result["unresolved_placements"],
            "source_provenance":"original RED4 worldStreamingBlock benchmark variant",
            "camera_marker_world_transform_verified":bool(doc.get("world_marker_resolved")),
        }
    packed=pack_listfile(records,record_versions={2:2})
    if validate_nef8_scene(packed)!=len(records):
        raise ValueError("Repacked scene failed NEF8 validation")
    for x in doc["placements"]:
        if not (PROJECT/"assets"/x["native_asset"]).is_file():
            raise FileNotFoundError(x["native_asset"])
    scene_tmp=SCENE.with_suffix(".nscn.recovered.tmp")
    manifest_tmp=MANIFEST.with_suffix(".json.recovered.tmp")
    scene_tmp.write_bytes(packed)
    manifest_tmp.write_text(json.dumps(doc,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    # Write only after all checks and temporary outputs succeed.
    scene_tmp.replace(SCENE)
    manifest_tmp.replace(MANIFEST)
    sync_metadata()
    result["status"]="merged"
    result["native_scene_records_after"]=len(records)
    result["placements_after"]=len(doc["placements"])
    result["lights_after"]=doc["native_scene_light_components"]
    result["source_scene_sha256_after"]=hashlib.sha256(SCENE.read_bytes()).hexdigest()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    parser.add_argument("--all-source-sectors",action="store_true",
                        help="Audit all original imported sector placements, not just the last batch")
    parser.add_argument("--actor-only",action="store_true",
                        help="Only append new source-backed entity appearance components")
    args=parser.parse_args()
    result,doc,records,new,lights=plan(
        all_source_sectors=args.all_source_sectors,actor_only=args.actor_only)
    if args.apply:
        if result["unresolved_placements"]:
            raise RuntimeError("Cannot accept incomplete actor visual merge; missing original YDR source")
        apply(result,doc,records,new,lights)
    OUT.mkdir(parents=True,exist_ok=True)
    report=OUT/"recovered_l0_scene_merge.json"
    report.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({k:v for k,v in result.items()
                      if k!="unresolved_source_meshes_ranked"},
                     ensure_ascii=False,indent=2))

if __name__=="__main__":
    main()
