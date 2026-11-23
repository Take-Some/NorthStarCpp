#!/usr/bin/env python3
"""Run the converted ActionRPG level with a managed NorthStar authority server.

Local TCP prototype for NorthStar Player; NOT UE NetDriver crossplay.
Requires that scripts/main.js has been rebuilt from project network settings.
Stops its owned server when Player closes. Does not kill unrelated processes.
"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
SERVER=ROOT/"tools"/"actionrpg_authority_server.cjs"
LOG=PROJECT/"migration"/"managed_network_player.log"

def run(*, smoke=False, host="127.0.0.1", port=27665, warp=False):
    client=json.loads((PROJECT/"migration"/"network_client_settings.json").read_text("utf-8"))
    if client.get("enabled") is not True:
        raise ValueError("Enable native client networking in network_client_settings.json")
    if not 1<=port<=65535:
        raise ValueError("Invalid authority TCP port")
    # For this managed single-machine run, the server/Player must agree on
    # their configured address. Remote LAN clients use server.cmd separately.
    if client["host"]!=host or client["port"]!=port:
        raise ValueError("Client settings and managed server endpoint disagree")
    node=shutil.which("node")
    if not node:raise RuntimeError("Node.js not installed")
    player=ROOT/"out"/"build"/"northstarcpp_player.exe"
    if not player.is_file():
        raise FileNotFoundError("NorthStar Player executable missing: "+str(player))
    proc_server=subprocess.Popen(
        [node,str(SERVER),"--host",host,"--port",str(port)],
        cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
        text=True,errors="replace")
    proc_player=None
    try:
        line=proc_server.stdout.readline().strip()
        if not line.startswith("[NorthStar ActionRPG] TCP authority listening"):
            raise RuntimeError("Dedicated authority failed to start: "+line[:600])
        print(line,flush=True)
        LOG.parent.mkdir(parents=True,exist_ok=True)
        # Launch the real player executable, not a command wrapper, otherwise
        # timed out smoke ends the wrapper but leaves its child orphaned.
        shared=ROOT/"engine"/"northstarcpp"/"resources"/"sharedAssets"
        cfg=json.loads((PROJECT/"northstarcpp.project.json").read_text("utf-8"))
        scene=PROJECT/cfg["startup_scene"]
        command=[str(player),"--explore","--scene",str(scene),
                 "--shared-assets",str(shared)]
        if warp or smoke:command.append("--warp")
        environment=os.environ.copy()
        environment.setdefault("NORTHSTARCPP_PHYSICS_PROVIDER","jolt")
        environment.setdefault("NORTHSTARCPP_RENDER_PROVIDER","d3d12")
        intentionally_terminated=False
        with LOG.open("w",encoding="utf-8") as writer:
            proc_player=subprocess.Popen(command,cwd=ROOT,env=environment,
                                         stdout=writer,stderr=subprocess.STDOUT)
            if smoke:
                try:proc_player.wait(timeout=18)
                except subprocess.TimeoutExpired:
                    intentionally_terminated=True
                    proc_player.terminate()
                    try:proc_player.wait(timeout=6)
                    except subprocess.TimeoutExpired:
                        proc_player.kill();proc_player.wait(timeout=4)
            else:
                print("[NorthStar] Player and authority running. Close Player to stop the owned server.",
                      flush=True)
                return_code=proc_player.wait()
                print("[NorthStar] Player exited with code",return_code,flush=True)
        lines=LOG.read_text("utf-8",errors="replace")
        joined="[ActionRPG.net] Joined NorthStar authority" in lines
        state="[ActionRPG.net] First authoritative RPG snapshot applied" in lines
        errors=[line for line in lines.splitlines()
                if "[ERROR]" in line or "[engine.script]" in line]
        print(json.dumps({"player_joined":joined,"snapshot_applied":state,
                          "player_exit_code":proc_player.returncode,
                          "smoke_ended_by_harness":intentionally_terminated,
                          "player_process_reaped":proc_player.poll() is not None,
                          "startup_errors":errors[-5:],"log":str(LOG)},
                         ensure_ascii=False,indent=2),flush=True)
        if smoke and (not joined or not state or errors or
                      (not intentionally_terminated and proc_player.returncode != 0)):
            raise SystemExit("Native Player network integration failed")
    finally:
        if proc_player and proc_player.poll() is None:
            proc_player.terminate()
            try:proc_player.wait(timeout=6)
            except subprocess.TimeoutExpired:
                proc_player.kill();proc_player.wait(timeout=4)
        proc_server.terminate()
        try:proc_server.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc_server.kill();proc_server.wait(timeout=4)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--smoke",action="store_true")
    parser.add_argument("--warp",action="store_true")
    parser.add_argument("--host",default="127.0.0.1")
    parser.add_argument("--port",type=int,default=27665)
    opts=parser.parse_args()
    run(smoke=opts.smoke,host=opts.host,port=opts.port,warp=opts.warp)
