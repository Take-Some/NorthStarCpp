#!/usr/bin/env python3
"""Validate 12 actual Unreal skinned models + real NorthStar rendered Player game loop.

A fast NEF8 --runtime-init-smoke alone does NOT load visible assets.
--smoke runs a bounded real --explore WARP game until asset loader is exercised.
A deliberately terminated test process is not a clean user Player exit.
"""
from __future__ import annotations
import argparse,gzip,hashlib,json,os,re,struct,subprocess,sys,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.dev.scene_binary import read_nef8_scene_records
from tools.create_terrain_explorer_demo import label
P=ROOT.parent/"Projects/ActionRPG_NorthStar"
M=P/"migration"
A=P/"assets"
MODEL_MANIFEST=M/"original_skinned_cook_report.json"
def checked():
    d=json.loads(MODEL_MANIFEST.read_text("utf8"))
    if d.get("schema")!="northstar.actionrpg.original_skeletal_meshes.v1" or d.get("cooked_native_ydd")!=12:
        raise ValueError("Not all 12 authentic UE SkeletalMeshes cooked")
    for item in d["meshes"]:
        ydd=A/item["model"]
        companion=A/item["companion"]
        if hashlib.sha256(ydd.read_bytes()).hexdigest()!=item["cooked_sha256"]:
            raise ValueError("Original skinned YDD content changed: "+str(ydd))
        xml=decode(companion.read_bytes())
        joint=xml.findall("./Skeleton/Joint")
        tag=xml.find("./Skeleton").get("source_format")
        if tag!="northstar.pc.joint_hierarchy.v1" or len(joint)!=item["bones"]:
            raise ValueError("Renderer cannot load native YMT schema: "+str(companion))
        if item["source_triangles"]!=item["native_triangles"]:
            raise ValueError("Native YDD lost original Unreal source polygons")
        raw=ydd.read_bytes()
        if raw[:4]!=b"NEF8" or struct.unpack_from("<H",raw,6)[0]!=2:
            raise ValueError("Wrong NorthStar NEF8 YDD kind")
        inflated=zlib.decompress(raw[-struct.unpack_from("<Q",raw,16)[0]:],-15)
        record_count=struct.unpack_from("<I",inflated,56)[0]
        if record_count!=item["native_sections"]:
            raise ValueError("Native YDD material section table mismatch")
    world=json.loads((M/"native_worlds/ActionRPG_P_NorthStar.json").read_text("utf8"))
    markers=world.get("source_wave_spawn_markers",[])
    if len(markers)!=5 or not world["qa_player"].get("original_unreal_character"):
        raise ValueError("Original Barbarous or five source NPC_SpawnBox markers missing")
    if any(m.get("marker_only") is not True or m.get("has_source_enemy_mesh") for m in markers):
        raise ValueError("Original source spawners must remain invisible markers")
    source_roster=json.loads((M/"original_enemy_class_roster.json").read_text("utf8"))
    exact=json.loads((A/"data/actionrpg_original_waves.json").read_text("utf8"))
    if len(source_roster["enemies"])!=4 or not exact["verified_exact_source_classes"]:
        raise ValueError("Source enemy roster or exact WaveProgression missing")
    if len(exact["waves"])!=5 or sum(len(group["enemies"])
        for w in exact["waves"]for group in w["groups"])!=49:
        raise ValueError("Original Unreal binary-source wave class count mismatch")
    original=ROOT.parent/"Projects/ActionRPG_UE5-main/Content/Blueprints/Progression/WavesProgression.uasset"
    if exact["source_waves_uasset_sha256"]!=hashlib.sha256(original.read_bytes()).hexdigest():
        raise ValueError("Original Unreal source WaveProgression changed")
    known={e["unreal_blueprint_class"]for e in source_roster["enemies"]}
    if any(cls not in known for w in exact["waves"] for group in w["groups"]
           for cls in group["enemies"]):
        raise ValueError("Unverified original enemy Blueprint in exact waves")
    # Real Unreal Montage/AnimNotify source provenance, not "50% animation"
    # synthetic hit timing. Keep native YCD segment references validated.
    montages=json.loads((A/"data/actionrpg_original_montages.json").read_text("utf8"))
    if (montages.get("schema")!="northstar.actionrpg.original_montage_event_timing.v1" or
            len(montages["montages"])!=20 or montages["all_original_notifies"]!=140):
        raise ValueError("Original source AnimMontage/AnimNotify catalog missing")
    unreal_content=ROOT.parent/"Projects/ActionRPG_UE5-main/Content"
    for profile in montages["montages"]:
        source=unreal_content/(profile["source"].removeprefix("/Game/")+".uasset")
        if hashlib.sha256(source.read_bytes()).hexdigest()!=profile["original_sha256"]:
            raise ValueError("Unreal AnimMontage original source changed")
        for clip in profile["segments"]:
            ref=clip["native_ycd"]
            if not ref or not (A/ref.split("@")[0]).is_file():
                raise ValueError("Unresolved original montage YCD segment")
        for event in profile["notifies"]:
            if (not 0<=event["begin"]<=profile["duration"]+.002 or
                    not 0<=event["duration"]<=30):
                raise ValueError("Invalid original Unreal AnimNotify event time")
    # Landscape scene geometry must satisfy actual renderer count at body+56.
    terrain=A/"models/unreal/Environment/Landscape_ActionRPG_P.ydr"
    blob=terrain.read_bytes()
    body=zlib.decompress(blob[128:],-15)
    if struct.unpack_from("<I",body,56)[0]!=1:
        raise ValueError("Landscape native drawable ABI part table still invalid")
    return {"original_skeletal_yd_count":len(d["meshes"]),
            "original_triangles":d["source_triangles"],
            "original_enemy_source_classes":len(source_roster["enemies"]),
            "original_player_visual":world["qa_player"]["original_unreal_character_model"],
            "original_source_spawn_markers":len(markers),
            "exact_original_wave_enemies":49,
            "original_ue_anim_montages":20,
            "original_ue_anim_notifies":140,
            "source_wave_assignment_verified":True}
def run_game_smoke():
    exe=ROOT/"out/build/northstarcpp_player.exe"
    scene=P/"ActionRPG_P_NorthStar.nscn"
    shared=ROOT/"engine/northstarcpp/resources/sharedAssets"
    log=M/"original_actor_render_smoke.log"
    env=os.environ.copy()
    env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
    env["NORTHSTARCPP_RENDER_PROVIDER"]="d3d12"
    args=[str(exe),"--explore","--warp","--scene",str(scene),
          "--shared-assets",str(shared)]
    with log.open("w",encoding="utf8") as f:
        proc=subprocess.Popen(args,cwd=ROOT,env=env,stdout=f,stderr=subprocess.STDOUT)
        terminated_by_harness=False
        try:
            code=proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            terminated_by_harness=True
            proc.terminate()
            try:code=proc.wait(timeout=6)
            except subprocess.TimeoutExpired:proc.kill();code=proc.wait(timeout=3)
    text=log.read_text("utf8",errors="replace")
    invalid=[line for line in text.splitlines()
             if ("Skipping invalid mesh" in line or
                 "Unsupported skeleton hierarchy" in line or
                 "Unsupported native drawable part table" in line or
                 "Native YCD playback explicitly rejected" in line or
                 "[ERROR]" in line)]
    # Full --explore never prints the --runtime-init-smoke READY marker.
    # Require concrete gameplay scripts and at least one actual AI physics
    # movement event after the D3D12 WARP frame loop begins.
    required=("[ActionRPG.encounter] Original Barbarous visual index=4",
              "[ActionRPG.camera] Source game third-person presentation active: third_person",
               "Physics-aware enemy pursuit active",
              "[ActionRPG.waves] Wave_1 started",
              "[ActionRPG.hud] CEF HTML5/CSS3 in-game HUD mounted")
    missing=[a for a in required if a not in text]
    if text.count("[ActionRPG.waves] source Wave_1 group=")!=5:
        missing.append("five exactly sourced original Wave_1 NPC runtime spawns")
    if not terminated_by_harness and code!=0:
        raise ValueError("Native Player exited with unexpected failure "+str(code))
    if invalid or missing:
        raise ValueError("Native rendered gameplay smoke failed: "+
                         json.dumps({"invalid":invalid[-6:],"missing":missing}))
    return {"jolt_d3d12_warp_game_loop":True,
            "barbarous_scene_bound":True,
            "original_third_person_camera_active":True,
            "source_wave_1_runtime_enemies_spawned":5,
            "native_physics_pursuit_executed":True,
            "asset_loader_rejection_count":0,
            "optional_animation_contact_grip_warnings":sum(
                1 for line in text.splitlines() if "[WARN] [engine.animation" in line),
            "smoke_ended_by_harness":terminated_by_harness,
            "actual_visual_screenshot_parity_verified":False,
            "live_playable_battle_manually_tested":False,
            "log":str(log.relative_to(P))}
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--smoke",action="store_true")
    a=parser.parse_args()
    state=checked()
    state["actual_game_runtime"]=run_game_smoke() if a.smoke else "not_run"
    state["schema"]="northstar.actionrpg.original_actor_render_acceptance.v1"
    out=M/"ORIGINAL_CHARACTERS_ACCEPTANCE.json"
    out.write_text(json.dumps(state,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({"status":"PASS",**state,"report":str(out)},
                     ensure_ascii=False,indent=2))
if __name__=="__main__":main()
