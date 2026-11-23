#!/usr/bin/env python3
"""Keep the benchmark HUD and project descriptor consistent with generated assets.

No game-file redistribution. These are source import counts, not claimed
GPU residency, photometric parity, or world registration.
"""
from __future__ import annotations
import json
import sys
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"

def run():
    source=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
    textures=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(encoding="utf8"))
    sys.path.insert(0,str(ROOT))
    from tools.qa.audit_cp77_untextured_sections import analyze
    coverage=analyze()
    script=PROJECT/"assets/scripts/main.js"
    text=script.read_text(encoding="utf8")
    updated={
        "entities":source["native_mesh_instances"],
        "meshes":len(source["assets"]),
        "sources":source["native_scene_light_components"],
        "textures":textures["imported_original_textures"],
        "sections":source["source_mesh_sections"],
        "sectors":source["source_sector_count"],
        "terrain":source.get("native_terrain_mesh_instances",0),
        "untextured":coverage["untextured_sections"],
        "markerVerified":1 if source.get("world_marker_resolved") else 0
    }
    original=re.search(r"const SOURCE_STATS = Object\.freeze\(\{[\s\S]*?\}\);",text)
    if original is None:
        raise ValueError("Benchmark HUD SOURCE_STATS missing; not patching unrelated script")
    replacement=("const SOURCE_STATS = Object.freeze({\n"+
                 "".join(f"    {name}:{value},\n" for name,value in updated.items())+
                 "});")
    script.write_text(text[:original.start()]+replacement+text[original.end():],encoding="utf8")
    project=PROJECT/"northstarcpp.project.json"
    config=json.loads(project.read_text(encoding="utf8"))
    config["name"]="Cyberpunk 2077 — Original Built-in Graphics Benchmark / NorthStar"
    config["description"]="Private imported Cyberpunk 2077 builtin benchmark area; source placements and partial REDengine materials. Full original shader/lighting parity not yet implemented."
    benchmark=config.setdefault("benchmark",{})
    benchmark.update({
        "scene":"official_benchmark.nscn",
        "cutscene":"cinematics/cp77_official_benchmark.camera-cutscene.json",
        "duration_seconds":74.93332,
        "warmup_seconds":5,
        "source_camera_samples":2100,
        "source_camera_simd_exact":True,
        "source_camera_marker_world_transform_verified":False,
        "native_scene_objects":source["native_mesh_instances"],
        "native_actor_visual_components":source.get("native_entity_actor_mesh_instances",0),
        "source_light_nodes":source["native_scene_light_components"],
        "source_xbm_images":textures["imported_original_textures"],
        "original_RED4_multilayer_blending_implemented":False,
        "gpu_timestamps_captured":False,
        "hud_asset":"ui/benchmark_hud.nui",
        "hud_metric_source":"native rendered-frame cadence pending; JS wall-clock update interval"
    })
    project.write_text(json.dumps(config,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return updated

if __name__=="__main__":
    print(json.dumps(run(),ensure_ascii=False,indent=2))
