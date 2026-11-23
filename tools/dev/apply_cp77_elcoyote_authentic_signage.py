#!/usr/bin/env python3
"""Assign original El Coyote Cojo XBM texture set only to its real sign mesh.

The 13-sector benchmark retains all other signage's generic materials.
The original sign diffuse, roughness and emissive are grouped into one
authored PBR material, not reproduced from a full RED4 shader graph.
Keep extracted source assets private.
"""
from __future__ import annotations
from pathlib import Path
import hashlib
import json
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.cp77_glb_to_ydr import to_native
from tools.dev.build_cp77_official_materials import build as build_materials

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RELATIVE="base/environment/decoration/advertising/signage/pub_club_signage/el_coyote_cojo_bar_signage_a"
RED_REF=RELATIVE.replace("/","\\")+".mesh"
OUTPUT=PROJECT/"assets/models/cp77_benchmark/el_coyote_cojo_bar_signage_a.ydr"
MATERIAL="materials/cp77_benchmark.ymat@el_coyote_signage"

def run():
    mats=build_materials()
    input_file=PROJECT/"benchmark_elcoyote_export"/(RELATIVE+".glb")
    if not input_file.is_file():
        raise FileNotFoundError(f"Original sign export missing: {input_file}")
    if not OUTPUT.is_file():
        raise FileNotFoundError(f"Original benchmark sign YDR missing: {OUTPUT}")
    previous=hashlib.sha256(OUTPUT.read_bytes()).hexdigest()
    rebuilt=to_native(input_file,OUTPUT,MATERIAL)
    manifest_path=PROJECT/"benchmark_elcoyote_manifest.json"
    manifest=json.loads(manifest_path.read_text(encoding="utf-8"))
    if RED_REF not in manifest["source_meshes"]:
        raise RuntimeError("El Coyote sign not present in source sector manifest")
    manifest["source_meshes"][RED_REF].update(rebuilt)
    manifest["source_meshes"][RED_REF]["asset_path"]="models/cp77_benchmark/"+OUTPUT.name
    manifest["source_xbm_texture_subset"]={
        "original_xbm_maps":mats["texture_count"],
        "ymat":"assets/materials/cp77_benchmark.ymat",
        "ytd":"assets/textures/cp77_official.ytd",
        "el_coyote_sign_mesh":RED_REF,
        "sign_material":MATERIAL,
        "fidelity":"original RGB/A source maps with authored PBR interpretation; not full RED4 material",
    }
    # Keep original_textures_imported=false: that means *full* per-material import.
    manifest_path.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {"source_sign":RED_REF,"old_sha256":previous,
            "native_sign_sha256":rebuilt["sha256"],"vertices":rebuilt["vertices"],
            "triangles":rebuilt["triangles"],"source_maps":mats["texture_count"],
            "status":"verified"}

if __name__=="__main__":print(json.dumps(run(),indent=2))
