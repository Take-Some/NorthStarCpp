#!/usr/bin/env python3
"""Incrementally restore source-verified, previously omitted CP2077 geometry.

The tool never fabricates a proxy, changes an existing mesh, drops a scene
object or modifies the installed game. It appends missing RED4 entity records
to the real NEF8 scene after source-verified GLB -> YDR conversion.

Original scene and manifest backups live in out/qa/cp77_geometry_restore.
"""
from __future__ import annotations

from collections import Counter
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_geometry_restore"

def sha256(data:bytes)->str:
    return hashlib.sha256(data).hexdigest()

def restore(*,apply:bool,limit:int=0)->dict:
    sys.path.insert(0,str(ROOT))
    import tools.create_cp77_official_benchmark as official
    from tools.dev.scene_binary import (
        read_nef8_scene_records,pack_listfile,validate_nef8_scene)
    from tools.dev.cp77_instanced_sector import instanced_rows
    from tools.dev.cp77_entity_visual_actors import actor_visual_rows
    from tools.dev.cp77_glb_parts_to_ydr import write_parts
    official.configure()
    original=json.loads(official.REPORT.read_text(encoding="utf-8"))
    scene_data=official.BENCH_SCENE.read_bytes()
    records=read_nef8_scene_records(scene_data)
    if len(records)!=original["native_scene_records"]:
        raise RuntimeError("Current NSCN and manifest disagree")
    old_assets=set(original["assets"])
    groups={
        "plain":official.source.instances(),
        "instanced":instanced_rows(official.SOURCE,official.RED_ORIGIN,official.RANGE)[0],
        "actors":actor_visual_rows(official.SOURCE,official.RED_ORIGIN,official.RANGE)[0],
    }
    placements={}
    missing=Counter()
    for kind,rows in groups.items():
        for row in rows:
            ref=row["mesh"]
            if ref in old_assets:continue
            placements.setdefault(ref,[]).append((kind,row))
            missing[ref]+=1
    candidates=sorted((ref for ref in placements
                       if official.resource_export_path(ref).is_file()),
                      key=lambda ref:(-missing[ref],ref))
    if limit:
        candidates=candidates[:limit]
    complete_refs=set(old_assets)|set(placements)
    stem_counts=Counter(Path(ref).stem.casefold() for ref in complete_refs)
    plan={"status":"dry-run" if not apply else "prepared",
          "candidates":len(candidates),
          "missing_unique_sources":len(missing),
          "missing_source_placements":sum(missing.values()),
          "recoverable_placements":sum(missing[ref] for ref in candidates),
          "new_source_meshes":[],
          "errors":{}}
    if not apply:return plan
    stage=OUT/"stage"
    stage.mkdir(parents=True,exist_ok=True)
    added={}
    for ref in candidates:
        try:
            glb=official.resource_export_path(ref)
            stem=Path(ref).stem
            if stem_counts[stem.casefold()]>1:
                stem+="_"+sha256(ref.encode("utf-8"))[:10]
            name=stem+".ydr"
            target=PROJECT/"assets/models/cp77_official"/name
            if target.exists() and ref not in old_assets:
                # The on-disk filename may belong to an older partial import.
                # Do not overwrite or guess ownership: use a stable depot-path
                # suffix even when the basename has no source-level collision.
                stem=Path(ref).stem+"_"+sha256(ref.encode("utf-8"))[:12]
                name=stem+".ydr"
                target=PROJECT/"assets/models/cp77_official"/name
                if target.exists():
                    raise RuntimeError("Target hash-namespaced model exists: "+name)
            temp=stage/name
            metadata=write_parts(glb,temp,
                lambda index,mesh_name,gltf_material:
                    official.section_material(ref,index,mesh_name,gltf_material))
            added[ref]=(temp,target,{
                **metadata,
                "asset_path":"models/cp77_official/"+name,
                "source_material_slots":official.original_part_materials(ref),
            })
        except Exception as exc:
            plan["errors"][ref]=str(exc)[:250]
    if not added:
        plan["status"]="no_valid_original_geometry"
        return plan
    uid=max(int(record[1]) for record in records)
    new_records=[]
    totals=Counter()
    for kind,rows in groups.items():
        for row in rows:
            if row["mesh"] not in added:continue
            uid+=1
            name="CP77 restored "+Path(row["mesh"]).stem[:36]+" "+str(uid)
            asset=added[row["mesh"]][2]["asset_path"]
            record=official.source.entity_at(name,uid,row,asset)
            new_records.append(record)
            original["placements"].append({
                **row,"entity_id":uid,"native_asset":asset,
            })
            totals[kind]+=1
    new_records_count=len(records)+len(new_records)
    packed=pack_listfile([*records,*new_records],record_versions={2:2})
    if validate_nef8_scene(packed)!=new_records_count:
        raise RuntimeError("Restored scene failed NEF8 validation")
    if read_nef8_scene_records(packed)[:len(records)]!=records:
        raise RuntimeError("Existing scene records changed during repack")
    for ref,(_,_,asset) in added.items():
        original["assets"][ref]=asset
    original.update({
        "native_compatible_assets":len(original["assets"]),
        "native_mesh_instances":len(original["placements"]),
        "native_plain_mesh_instances":original["native_plain_mesh_instances"]+
            totals["plain"],
        "native_world_instanced_mesh_instances":
            original["native_world_instanced_mesh_instances"]+totals["instanced"],
        "native_entity_actor_mesh_instances":
            original["native_entity_actor_mesh_instances"]+totals["actors"],
        "native_scene_records":new_records_count,
        "source_mesh_sections":sum(asset["parts"]
                                   for asset in original["assets"].values()),
    })
    original["original_world_instanced_unexported"]=max(0,
        original["original_world_instanced_transforms_in_range"]-
        original["native_world_instanced_mesh_instances"])
    original["source_entity_actor_unexported"]=max(0,
        original["source_entity_actor_visual_components"]-
        original["native_entity_actor_mesh_instances"])
    manifest_bytes=(json.dumps(original,ensure_ascii=False,indent=2)+"\n").encode("utf-8")
    new_asset_targets=[(temp,target) for temp,target,_ in added.values()]
    backup=OUT/"backup"
    backup.mkdir(parents=True,exist_ok=True)
    oldscene=backup/("official_benchmark_"+sha256(scene_data)[:12]+".nscn")
    oldmanifest=backup/("official_benchmark_"+sha256(
        official.REPORT.read_bytes())[:12]+".json")
    if not oldscene.exists():oldscene.write_bytes(scene_data)
    if not oldmanifest.exists():shutil.copy2(official.REPORT,oldmanifest)
    staged_scene=stage/"official_benchmark.nscn"
    staged_report=stage/"official_benchmark_manifest.json"
    staged_scene.write_bytes(packed)
    staged_report.write_bytes(manifest_bytes)
    published=[]
    try:
        for temp,target in new_asset_targets:
            target.parent.mkdir(parents=True,exist_ok=True)
            os.replace(temp,target)
            published.append(target)
        os.replace(staged_scene,official.BENCH_SCENE)
        os.replace(staged_report,official.REPORT)
        from tools.dev.verify_cp77_benchmark_materials import verify_materials
        covered=verify_materials(PROJECT,original)
        if not covered.get("references_valid"):
            raise RuntimeError("Material coverage check failed")
    except Exception:
        official.BENCH_SCENE.write_bytes(scene_data)
        official.REPORT.write_bytes(oldmanifest.read_bytes())
        for target in published:target.unlink(missing_ok=True)
        raise
    plan.update({
        "status":"applied",
        "new_source_meshes":list(added),
        "new_model_assets":len(added),
        "new_placements":dict(totals),
        "new_scene_records":new_records_count,
        "remaining_unexported_placements":sum(missing.values())-
            sum(missing[ref] for ref in added),
        "backup_scene":str(oldscene),
        "materials_valid":True,
    })
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"last_import.json").write_text(
        json.dumps(plan,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return plan

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    parser.add_argument("--limit",type=int,default=0,
                        help="Optional transaction batch; zero imports all available")
    args=parser.parse_args()
    if args.limit<0:parser.error("limit must be nonnegative")
    print(json.dumps(restore(apply=args.apply,limit=args.limit),
                     ensure_ascii=False,indent=2))
