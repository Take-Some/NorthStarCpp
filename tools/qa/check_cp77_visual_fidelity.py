#!/usr/bin/env python3
"""Source-grounded fidelity acceptance gate for the CP2077 benchmark.

A mesh placement or a successful scene load is NOT evidence that its material,
source appearance, camera marker, sector coverage, or rendered image is correct.
This gate fails closed until all verified source dependencies are present.
"""
from __future__ import annotations
import argparse,json,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
sys.path.insert(0,str(ROOT))
from tools.qa.audit_cp77_untextured_sections import analyze

def inspect()->dict:
    scene=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
    materials=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(encoding="utf8"))
    layers=json.loads((PROJECT/"cp77_full_multilayer_binding_manifest.json").read_text(encoding="utf8"))
    camera=json.loads((PROJECT/"official_benchmark_camera_manifest.json").read_text(encoding="utf8"))
    npc_path=PROJECT/"assets/characters/cp77/benchmark_npc_roster.json"
    npc=json.loads(npc_path.read_text(encoding="utf8")) if npc_path.is_file() else {}
    untextured=analyze()
    parity_path=ROOT/"out/qa/cp77_opt_round7/source_placement_parity.json"
    parity=json.loads(parity_path.read_text(encoding="utf8")) if parity_path.exists() else {}
    variant_path=ROOT/"out/qa/cp77_opt_round7/benchmark_variant_sector_recovery.json"
    variants=json.loads(variant_path.read_text(encoding="utf8")) if variant_path.exists() else {}
    frame_path=ROOT/"out/qa/cp77_opt_round7/reference_frame_comparison_evaluated.json"
    frame=json.loads(frame_path.read_text(encoding="utf8")) if frame_path.exists() else {}
    hlod_path=ROOT/"out/qa/cp77_opt_round7/benchmark_hlod_recovery.json"
    hlod=json.loads(hlod_path.read_text(encoding="utf8")) if hlod_path.exists() else {}
    corridor_path=ROOT/"out/qa/cp77_opt_round7/camera_corridor_l0_coverage.json"
    corridor=json.loads(corridor_path.read_text(encoding="utf8")) if corridor_path.exists() else {}
    camera_asset=json.loads((PROJECT/"assets/cinematics/cp77_official_benchmark.camera-cutscene.json").read_text(encoding="utf8"))
    camera_far=max(float(k["far"]) for shot in camera_asset["shots"] for k in shot["track"]["keyframes"])
    entities=scene.get("entity_actor_resolution_report",{})
    total=untextured["total_drawable_sections"]
    unmapped=untextured["untextured_sections"]
    def count(key):
        return int(entities.get(key,0))
    blockers=[]
    if (not parity or parity.get("native_placements")!=scene.get("native_mesh_instances")
            or parity.get("source_all_sector_files")!=len(list(
                (PROJECT/"benchmark_elcoyote_sectors").rglob("*.streamingsector.json")))):
        blockers.append({"id":"source_placement_parity_audit",
            "description":"Current source placement audit missing or out of date"})
    elif parity.get("missing_placements",0) or parity.get("unexpected_native_placements",0):
        blockers.append({"id":"source_geometry_coverage",
            "count":parity.get("missing_placements",0),
            "description":"Source mesh placements missing or unexpectedly duplicated"})
    variant_rows=variants.get("benchmark_variants",[])
    missing_l0=[v for v in variant_rows if v["tier"]==0 and
                not (PROJECT/"benchmark_elcoyote_sectors"/Path(v["depot_path"]).with_suffix(
                    ".streamingsector.json")).is_file()]
    missing_hlod=[v for v in variant_rows if v["tier"]>0 and
                  not any((PROJECT/directory/Path(v["depot_path"]).with_suffix(
                      ".streamingsector.json")).is_file() for directory in
                      ("benchmark_elcoyote_sectors","benchmark_hlod_sectors"))]
    if not variant_rows or missing_l0:
        blockers.append({"id":"benchmark_variant_l0_sector_coverage",
            "count":len(missing_l0),
            "description":"Original benchmark-variant L0 sectors not fully verified"})
    if missing_hlod:
        blockers.append({"id":"benchmark_variant_hlod_coverage",
            "count":len(missing_hlod),
            "description":"Original benchmark HLOD source sectors not yet extracted"})
    if not hlod.get("render_selection_verified"):
        blockers.append({"id":"benchmark_hlod_runtime_selection",
            "description":"Source HLOD recovered, but distance-based LOD switching and GPU readiness not verified"})
    from tools.qa.recover_cp77_camera_corridor_l0 import inventory as corridor_inventory
    corridor_missing=sum(x["distance_to_camera_aabb_m"]<=100 and not x["present"]
                         for x in corridor_inventory())
    if corridor_missing:
        blockers.append({"id":"camera_corridor_near_l0_coverage",
            "count":corridor_missing,
            "description":"Provisional camera path still lacks nearby source L0 sectors"})
    frame_pass=(frame.get("status")=="PASS"
                and frame.get("source_scene_sha256")==camera.get("source_scene_sha256")
                and camera.get("source_marker_world_transform_verified")
                and frame.get("camera_marker_world_transform_verified")
                and frame.get("pairs_evaluated",0)>=6
                and frame.get("pairs_passed")==frame.get("pairs_evaluated")
                and len(frame.get("pair_results",[]))==frame.get("pairs_evaluated")
                and all(r.get("status")=="PASS" for r in frame.get("pair_results",[])))
    # Re-evaluate the source evidence and frame hashes instead of trusting an
    # editable JSON status field or synthetic generated image evidence.
    if frame_pass:
        from tools.qa.compare_cp77_benchmark_frames import compare, EVIDENCE, PLAN
        try:
            current=compare(PLAN,EVIDENCE)
            frame_pass=(current["status"]=="PASS"
                        and current.get("capture_evidence_sha256")==frame.get("capture_evidence_sha256"))
        except (ValueError, OSError, KeyError, TypeError):
            frame_pass=False
    if not frame_pass:
        blockers.append({"id":"original_reference_frame_comparison",
            "description":"Matched real original/NorthStar GPU frames and provenance have not passed strict re-evaluation"})
    if unmapped:
        blockers.append({"id":"source_material_maps","count":unmapped,
            "description":"Mesh sections without original verified texture or layer maps"})
    if layers.get("unresolved_slots"):
        blockers.append({"id":"multilayer_stacks","count":len(layers["unresolved_slots"]),
            "description":"Original multilayer source stacks not yet compiled"})
    if count("appearance_not_resolved"):
        blockers.append({"id":"source_appearances","count":count("appearance_not_resolved"),
            "description":"Source entity appearances not resolved"})
    if count("entity_without_resolved_mesh_component"):
        blockers.append({"id":"source_entity_meshes",
            "count":count("entity_without_resolved_mesh_component"),
            "description":"Source entities without resolved visual mesh components"})
    if not scene.get("world_marker_resolved") or not camera.get("source_marker_world_transform_verified"):
        blockers.append({"id":"benchmark_camera_registration",
            "description":"Original #benchmark_sm_scene world position and orientation unverified"})
    # The benchmark activates a real source 35-character community. Mesh
    # records alone must NEVER satisfy its skinned/animated NPC requirement.
    npc_count=int(npc.get("npc_count",0))
    if npc_count!=35:
        blockers.append({"id":"original_benchmark_npc_community",
            "description":"Original 35-character benchmark community source roster absent"})
    if len(npc.get("available_native_source_rigs",{}))<3 or len(
        npc.get("available_native_original_motion_clips",{}))<3:
        blockers.append({"id":"original_benchmark_skeleton_animation_sources",
            "description":"Source-backed RED4 rigs or decoded original animations unavailable"})
    if npc.get("missing_source_character_bindings",npc_count):
        blockers.append({"id":"benchmark_npc_tweakdb_bindings",
            "count":npc.get("missing_source_character_bindings",npc_count),
            "description":"Community CharacterRecord IDs not bound to exact RED4 entity/appearance sources"})
    if npc.get("source_workspot_references_verified",0)!=npc.get(
        "source_workspot_references_total",-1):
        blockers.append({"id":"benchmark_npc_workspots",
            "count":npc.get("source_workspot_references_total",0)-
                    npc.get("source_workspot_references_verified",0),
            "description":"Original NPC workspot source NodeRefs not all uniquely registered"})
    if not npc.get("original_skeletal_npc_runtime_verified"):
        blockers.append({"id":"benchmark_original_skinned_npc_gpu_playback",
            "count":npc_count,
            "description":"No verified original skinned YDD, 71-joint YMT/YCD playback, and GPU capture of active benchmark NPCs"})
    if not layers.get("RED4_microblend_curves_and_shader_parity"):
        blockers.append({"id":"red4_material_shader_parity",
            "description":"RED4 microblend curves and shader semantics incomplete"})
    if "NOT IMPLEMENTED" in str(scene.get("original_reflections","")):
        blockers.append({"id":"environment_reflections",
            "description":"Original environment probes and reflections not connected"})
    if "not reconstructed" in str(scene.get("terrain_shader_parity","")).lower():
        blockers.append({"id":"terrain_splat_weights",
            "description":"Original RED4 terrain splat weights not reconstructed"})
    return {
        "schema":"northstar.cp77.visual-fidelity-gate.v1",
        "status":"PASS" if not blockers else "FAIL",
        "source_scene":scene.get("source_origin"),
        "registered_placements":scene.get("native_mesh_instances"),
        "unique_imported_mesh_assets":scene.get("native_compatible_assets"),
        "source_mesh_sections":total,
        "source_geometry_parity":parity.get("status","NOT_AUDITED"),
        "source_geometry_missing_placements":parity.get("missing_placements"),
        "benchmark_l0_sectors_missing":len(missing_l0),
        "benchmark_hlod_sectors_missing":len(missing_hlod),
        "camera_corridor_l0_missing_within_100m":corridor_missing,
        "reference_frame_comparison":"PASS" if frame_pass else frame.get("status","NOT_CAPTURED"),
        "sections_without_verified_original_maps":unmapped,
        "verified_map_coverage_percent":round(100*(total-unmapped)/total,2) if total else 0,
        "affected_placements_with_repeated_sections":untextured["untextured_authored_placements"],
        "material_categories":untextured["categories"],
        "original_xbm":materials.get("imported_original_textures"),
        "camera_marker_verified":bool(scene.get("world_marker_resolved") and camera.get("source_marker_world_transform_verified")),
        "original_benchmark_npc_count":npc_count,
        "available_original_npc_rigs":len(npc.get("available_native_source_rigs",{})),
        "original_npc_motion_clips_converted":len(npc.get("available_native_original_motion_clips",{})),
        "original_npc_gpu_playback_verified":bool(npc.get("original_skeletal_npc_runtime_verified")),
        "source_appearance_unresolved":count("appearance_not_resolved"),
        "source_entity_mesh_unresolved":count("entity_without_resolved_mesh_component"),
        "camera_far_plane_m":camera_far,
        "source_selection_radius_m":185,
        "radius_is_less_than_camera_far_plane":True,
        "blockers":blockers,
        "note":"PASS requires source and visual parity; numerical asset counts alone are insufficient. GPU screenshots still require separate image-based review.",
    }

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--output",type=Path,
        default=ROOT/"out/qa/cp77_opt_round7/visual_fidelity_gate.json")
    args=parser.parse_args()
    report=inspect()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({k:v for k,v in report.items() if k!="material_categories"},ensure_ascii=False,indent=2))
    raise SystemExit(0 if report["status"]=="PASS" else 2)
