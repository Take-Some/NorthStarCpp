#!/usr/bin/env python3
"""Two independent live NorthStar D3D12/Jolt Players + original-source server.

The server owns WaveProgression class spawns and player movement snapshots.
Each real Player must see the other original Barbarous plus all five
original source Wave1 Goblins. This is NOT authoritative Jolt PvE combat.
"""
from __future__ import annotations
import argparse,json,os,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
P=ROOT.parent/"Projects/ActionRPG_NorthStar"
LOG=P/"migration"
SETTINGS=json.loads((LOG/"network_client_settings.json").read_text("utf8"))
SCRIPTS=ROOT/"tools"
def assert_private_default():
 if SETTINGS["host"]!="127.0.0.1" or SETTINGS["port"]!=27665:
  raise ValueError("Test only runs on existing original loopback endpoint")
def run(seconds=18):
 assert_private_default()
 log_server=LOG/"two_live_player_acceptance_server.log"
 files=[LOG/"two_live_player_acceptance_a.log",
        LOG/"two_live_player_acceptance_b.log"]
 player=ROOT/"out/build/northstarcpp_player.exe"
 node=r"C:\Program Files\nodejs\node.exe"
 env=os.environ.copy()
 env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
 env["NORTHSTARCPP_RENDER_PROVIDER"]="d3d12"
 args=[str(player),"--explore","--warp",
       "--scene",str(P/"ActionRPG_P_NorthStar.nscn"),
       "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
 server_args=[node,str(SCRIPTS/"actionrpg_authority_server.cjs"),
              "--host","127.0.0.1","--port","27665"]
 children=[]
 try:
  with log_server.open("w",encoding="utf8")as server_log,files[0].open("w",encoding="utf8")as first_log,files[1].open("w",encoding="utf8")as second_log:
   svr=subprocess.Popen(server_args,cwd=ROOT,stdout=server_log,stderr=subprocess.STDOUT)
   children.append(svr)
   time.sleep(.8)
   if svr.poll() is not None:raise RuntimeError("Dedicated authority terminated before Player")
   first=subprocess.Popen(args,cwd=ROOT,env=env,stdout=first_log,stderr=subprocess.STDOUT)
   children.append(first)
   time.sleep(1.25)
   second=subprocess.Popen(args,cwd=ROOT,env=env,stdout=second_log,stderr=subprocess.STDOUT)
   children.append(second)
   time.sleep(seconds)
   if svr.poll() is not None:raise RuntimeError("Dedicated authority stopped during multiplayer")
  checks=[]
  for file in files:
   text=file.read_text("utf8",errors="replace")
   details={
      "log":str(file.relative_to(P)),
      "joined":"[ActionRPG.net] Joined NorthStar authority" in text,
      "server_snapshot":"First authoritative RPG snapshot applied" in text,
      "original_remote_player":text.count("[ActionRPG.net.world] Replicated original Barbarous remote actor="),
      "original_wave1_enemy_visuals":text.count("[ActionRPG.net.world] Replicated source NPC NPC_Goblin_Level_01_C"),
      "native_scene_errors":sum("[ERROR]" in l or "Skipping invalid mesh" in l or
          "Source-original remote actor" in l for l in text.splitlines())
   }
   checks.append(details)
   if (not details["joined"] or not details["server_snapshot"] or
       details["original_remote_player"]!=1 or
       details["original_wave1_enemy_visuals"]!=5 or details["native_scene_errors"]):
    raise RuntimeError("Live multi-Player actor replication failed: "+json.dumps(details))
  report={
   "schema":"northstar.actionrpg.two_live_player_acceptance.v1",
   "status":"PASS",
   "dedicated_authority":"northstar.actionrpg.net.v1",
   "simultaneous_native_player_processes":2,
   "each_remote_original_barbarous_loaded":True,
   "each_five_exact_source_wave1_goblins_loaded":True,
   "server_owned_character_movement_intent":True,
   "authoritative_jolt_hit_validation":False,
   "original_unreal_netdriver_interoperability":False,
   "manual_visual_pixel_parity":False,
   "harness_terminated_players":True,
   "clients":checks
  }
  output=LOG/"TWO_PLAYER_ACCEPTANCE.json"
  output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n","utf8")
  print(json.dumps(report,ensure_ascii=False,indent=2))
  return report
 finally:
  for child in reversed(children):
   if child.poll() is None:
    child.terminate()
    try:child.wait(timeout=6)
    except subprocess.TimeoutExpired:
     child.kill();child.wait(timeout=3)
if __name__=="__main__":
 cli=argparse.ArgumentParser()
 cli.add_argument("--smoke",action="store_true")
 a=cli.parse_args()
 run(seconds=17 if a.smoke else 23)
