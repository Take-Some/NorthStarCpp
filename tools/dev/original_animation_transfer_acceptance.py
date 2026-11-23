#!/usr/bin/env python3
"""Unified acceptance gate for exact original Ellie & Isaac motion in Player.

A large native source-channel archive does not imply playable body poses.
This records which ORIGINAL sources, joint bindings and frame-perfect YCD v3
are independently verified, and exits unsuccessfully in --strict mode until
the latter exists. No original game files are copied into sharedAssets.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from collections import Counter
from tools.dev.verify_original_ycd_library_against_paks import verify
from tools.dev.audit_original_ycd_parity import audit as audit_runtime
from tools.dev.prepare_original_animation_import import prepare
from tools.dev.verify_native_skeleton_bindings import inspect,SOURCES

ROOT=Path(__file__).resolve().parents[2]
LIBRARY=ROOT/"out/tlou2_native/staged_ycd/library"
REPORT=ROOT/"out/tlou2_native/original_animation_transfer_acceptance.json"
ISAAC_CINEMATIC=ROOT/"out/tlou2_native/staged_ycd/isaac_actor/manifest.json"
ISAAC_STREAM_INDEX=ROOT/"out/tlou2_native/isaac_cinematic_stream_ice_index.json"
ISAAC_BOUND_ICE=ROOT/"out/tlou2_native/isaac_original_ice/manifest.json"
ROLES=(
 "idle","walk","run","sprint","walk_backward","run_backward",
 "walk_strafe_left","walk_strafe_right","run_strafe_left",
 "run_strafe_right","jump","fall","land_soft","land_medium",
 "land_hard","crouch_idle",
)
def analyze():
    parity=verify(LIBRARY)
    manifest=json.loads((LIBRARY/"manifest.json").read_text("utf8"))
    source=prepare()
    isaac_cinematic=json.loads(ISAAC_CINEMATIC.read_text("utf8")) if ISAAC_CINEMATIC.is_file() else None
    isaac_streams=json.loads(ISAAC_STREAM_INDEX.read_text("utf8")) if ISAAC_STREAM_INDEX.is_file() else None
    isaac_bound=json.loads(ISAAC_BOUND_ICE.read_text("utf8")) if ISAAC_BOUND_ICE.is_file() else None
    native=audit_runtime()
    rigs={name:inspect(name,path) for name,path in SOURCES.items()}
    matched={ (item["actor"],item["role"]):item for item in native["results"]}
    # Source clip IDs are from the ORIGINAL extracted PAK, not derived by
    # filename heuristics, which can misassign characters in cinematics.
    entries=[]
    for actor in ("ellie","isaac"):
        for role in ROLES:
            record=matched.get((actor,role),{})
            verified_source=(source["ellie_requested_originals"].get(role)
                             if actor=="ellie" else None)
            entries.append({
                "actor":actor,"role":role,
                "original_actor_source_identified":verified_source is not None,
                "original_ice_sha256":(verified_source["source_sha256"]
                                       if verified_source else None),
                "original_ice_frames":(verified_source["frames"]
                                      if verified_source else None),
                "runtime_asset_status":record.get("status","not_audited"),
                "playable_original_ycd_verified":False,
                "uncompressed_skeletal_ice_complete":False,
                "source_channel_to_ymt_joint_binding_complete":False,
                "source_joint_rig_primary_bind_verified":rigs[actor]["primary_binds_match"],
            })
    return {
        "schema":"northstar.original_animation_transfer_acceptance.v1",
        "status":"READY" if all(e["playable_original_ycd_verified"]
                                 for e in entries) else "BLOCKED_FULL_ICE_AND_BINDING",
        "source_library_parity_status":parity["status"],
        "source_library_reencoded_bytes":parity["counts"].get("source_bytes_verified",0),
        "source_library_verified_ycd":parity["counts"].get("verified_ycd",0),
        "source_library_verified_trs_channels":parity["counts"].get("trs_channels_verified",0),
        "source_library_verified_samples":parity["counts"].get("trs_samples_verified",0),
        "source_original_anim_total":manifest["total_original_anim_entries"],
        "source_original_anim_unconverted":len(manifest["unconverted_original_anims"]),
        "original_actor_specific_isaac_anim_refs":(
            isaac_cinematic["verified_original_actor_records"] if isaac_cinematic else 0),
        "isaac_actor_specific_cinematic_ycd_v4":(
            isaac_cinematic["staged_nonplayable_ycd"] if isaac_cinematic else 0),
        "isaac_original_gameplay_locomotion_verified":False,
        "isaac_multiactor_stm_ice_chunks_verified":(
            isaac_streams["totals"]["verified_ice_chunks"] if isaac_streams else 0),
        "isaac_stm_actor_binding_verified":bool(isaac_bound and isaac_bound["source_actor_binding_verified"]),
        "isaac_original_joint_hierarchy_actor_hash_verified":bool(
            isaac_bound and isaac_bound["actor_hash_matches_source_joint_hierarchy"]),
        "isaac_actor_bound_original_ice_clips":(
            isaac_bound["original_isaac_ice_clips"] if isaac_bound else 0),
        "isaac_actor_bound_compressed_ice_bytes":(
            isaac_bound["original_isaac_total_compressed_bytes"] if isaac_bound else 0),
        "isaac_actor_bound_ice_all_codec_v6":bool(isaac_bound and all(
            c["ice_codec_version"]==6 for c in isaac_bound["clips"])),
        "verified_primary_source_joint_counts":{
            "ellie":rigs["ellie"]["source_primary_authored_count"],
            "isaac":rigs["isaac"]["source_primary_authored_count"],
        },
        "playable_original_full_body_ycd_installed":0,
        "playable_roles_required":len(entries),
        "playable_roles_passed":sum(e["playable_original_ycd_verified"] for e in entries),
        "roles":entries,
        "remaining": [
            "Full proprietary ICE 6/7 skeletal decompressor and independent frame parity",
            "Opaque source channel hashes must be bound to original YMT joint IDs",
            "Isaac now has 272 actor-bound original cinematic ICE v6 chunks; gameplay locomotion sources still unverified",
            "Only then convert full motion to playable YCD v3 and install atomically"
        ],
    }

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--strict",action="store_true",help="Require all playable original YCD v3")
    p.add_argument("--report",type=Path,default=REPORT)
    args=p.parse_args()
    state=analyze()
    args.report.parent.mkdir(parents=True,exist_ok=True)
    args.report.write_text(json.dumps(state,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print("SOURCE_PARITY",state["source_library_parity_status"],
          "YCD_V4",state["source_library_verified_ycd"],
          "RAW_TRS",state["source_library_verified_trs_channels"])
    print("ORIGINAL ANIM ENTRIES",state["source_original_anim_total"],
          "UNCONVERTED",state["source_original_anim_unconverted"])
    print("PLAYABLE ORIGINAL YCD v3",state["playable_roles_passed"],"of",
          state["playable_roles_required"])
    print("ISAAC EXPLICIT SOURCE REFERENCES",state["original_actor_specific_isaac_anim_refs"])
    print("STATUS",state["status"])
    if args.strict and state["status"]!="READY":raise SystemExit(2)
if __name__=="__main__":main()
