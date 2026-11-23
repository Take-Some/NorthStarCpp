"""Runtime Jolt/V8 integration test for the independent AbbyPistolDemo project.

Temporarily adds QA callbacks to a copied project; never edits authored
project files. Requires a built player, scripting provider, and a Windows
desktop session with a functional Vulkan provider.
"""
from __future__ import annotations
import json
import re
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker

QA = r'''
let frames=0;
Events.on("start",()=>{
    if(!Player.hasPawn || Player.inventory.weapons.equipped!==null)
        throw Error("Player must begin with empty weapon slot");
    engine.storage.saves.write("scripting_start",JSON.stringify({
        phase:"start",pawn:Player.entityId,equipped:false
    }));
});
Events.on("update",(dt)=>{
    if(++frames!==5)return;
    const gun=[...Scene.iterate()].find(
        x=>typeof x?.name==="string" && x.name.includes("Pistol"));
    if(!gun || Player.inventory.weapons.equipped!==null)
        throw Error("Unarmed player or world pistol is missing");
    engine.storage.saves.write("scripting_update",JSON.stringify({
        phase:"update",frames,pistolOnGround:true,
        worldEntity:gun.name,dt
    }));
    engine.session.lifecycle.quit();
});
Events.on("stop",()=>{
    engine.storage.saves.write("scripting_stop",JSON.stringify({phase:"stop",frames}));
});
'''

QA_INDEPENDENT = r"""
const QaEvents=NorthStar.modules.engine.Events;
const QaPrefab=NorthStar.modules.engine.Prefab;
let qaCharacter=null,qaFrames=0;
QaEvents.on("start",()=>{
    // No character controller and no equipped weapon are required.
    qaCharacter=QaPrefab.instantiate("prefabs/characters/abby.nprefab",{
        position:{x:4,y:0,z:9}
    });
    const abby=Scene.findByName("Abby");
    if(!qaCharacter?.alive || !abby ||
       Scene.findByName("Pistol") || Player.enabled)
        throw new Error("Independent Abby prefab improperly coupled to Player/weapon");
    // An NPC can override the prefab's authored initial idle with another YCD.
    Scene.playAnimation(qaCharacter.root.index,
      "characters/abby/animations/mm-explore.ycd@abby-mm-explore-walk-loop-fw");
    engine.storage.saves.write("scripting_start",JSON.stringify({
        phase:"start",prefab:"Abby",npc:abby.name,weapon:false,player:false
    }));
});
QaEvents.on("update",()=>{
    ++qaFrames;
    if(qaFrames===5) {
        engine.storage.saves.write("scripting_update",JSON.stringify({
            phase:"update",frames:qaFrames,npcAlive:qaCharacter.alive
        }));
        engine.session.lifecycle.quit();
    }
});
QaEvents.on("stop",()=>{
    if(qaCharacter)qaCharacter.destroy();
    engine.storage.saves.write("scripting_stop",JSON.stringify({
        phase:"stop",frames:qaFrames
    }));
});
"""

def run(player:Path,seconds:int=30,no_weapon:bool=False):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-abby-qa-",ignore_cleanup_errors=True) as tmp:
        root=Path(tmp)
        game=root/"game"
        shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",game)
        if os.environ.get("NORTHSTARCPP_QA_NO_ARMS")=="1":
            config=game/"assets/scripts/playerConfig.js"
            config.write_text(config.read_text("utf-8").replace(
                "firstPersonArms: true","firstPersonArms: false"),encoding="utf-8")
        if no_weapon:
            config=game/"assets/scripts/playerConfig.js"
            source=config.read_text("utf-8")
            assert source.count("Player.configure({\n    enabled: true,")==1
            source=source.replace("Player.configure({\n    enabled: true,",
                "Player.configure({\n    enabled: false,",1)
            assert source.count("    weapon: {\n        enabled: true,")==1
            source=source.replace("    weapon: {\n        enabled: true,",
                "    weapon: {\n        enabled: false,",1)
            config.write_text(source,encoding="utf-8")
        entry=game/"assets/scripts/main.js"
        source=entry.read_text("utf-8")
        # Only the QA copy drops the HUD when testing native skinning on
        # providers that do not implement the optional GPU UI compositor.
        if os.environ.get("NORTHSTARCPP_QA_NO_HUD")=="1":
            first=source.index("    #hud() {")
            last=source.index("    #follow() {",first)
            source=source[:first]+"    #hud() {}\n\n"+source[last:]
        entry.write_text(source+"\n"+
            (QA_INDEPENDENT if no_weapon else QA),encoding="utf-8")
        appdata=root/"LocalAppData"
        appdata.mkdir()
        logs=root/"logs"
        logs.mkdir()
        env=os.environ.copy()
        env["LOCALAPPDATA"]=str(appdata)
        env["NORTHSTARCPP_LOG_DIRECTORY"]=str(logs)
        env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
        env["NORTHSTARCPP_RENDER_PROVIDER"]="vulkan"
        cmd=[str(player),
            "--explore","--scene",
            str((game/"main.nscn").resolve()),"--shared-assets",
            str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
        stdout=root/"stdout.log";stderr=root/"stderr.log"
        with stdout.open("wb") as out,stderr.open("wb") as err:
            proc=subprocess.Popen(cmd,cwd=player.parent,env=env,stdout=out,stderr=err)
            timed_out=False
            try:proc.wait(seconds)
            except subprocess.TimeoutExpired:
                timed_out=True
                proc.kill()
                proc.wait(10)
        errors=stderr.read_text("utf-8",errors="replace")
        loglines=[]
        for log in logs.glob("*.log"):
            loglines.extend(log.read_text("utf-8",errors="replace").splitlines()[-25:])
        skydome_ok=any("phase=renderer.sky status=PASS" in line
                       for log in logs.glob("*.log")
                       for line in log.read_text("utf-8",errors="replace").splitlines())
        viewmodel_lines=[line for line in errors.splitlines()
            if "[engine.character]" in line or "[WARN]" in line or "[PERF]" in line or "YCD animation" in line]
        if timed_out or proc.returncode!=0:
            raise RuntimeError(
                f"Native Player exit={proc.returncode}, timed_out={timed_out}\n"
                + errors[-18000:]+"\n" + "\n".join(loglines[-90:]))
        if not skydome_ok:
            raise RuntimeError("Renderer did not complete authored skydome bootstrap")
        if no_weapon:
            markers={name:read_marker(appdata,name)
                     for name in ("scripting_start","scripting_update","scripting_stop")}
            assert markers["scripting_start"]["npc"]=="Abby",markers
            assert markers["scripting_start"]["player"] is False,markers
            assert markers["scripting_start"]["weapon"] is False,markers
            assert markers["scripting_update"]["npcAlive"] is True,markers
            assert markers["scripting_stop"]["frames"]==5,markers
            assert "[engine.character] " not in errors or "arm vertices" not in errors
            print(json.dumps({"native_runtime":"PASS",
                "scenario":"independent animated Abby NPC, no Player, no weapon",
                "skydome_pass":skydome_ok,"markers":markers,
                "log_tail":loglines[-5:]},ensure_ascii=False))
            return
        # No weapon should be equipped until the player actually presses E.
        # Model and material GPU acceptance is tracked separately.
        markers={name:read_marker(appdata,name)
                 for name in ("scripting_start","scripting_update","scripting_stop")}
        assert markers["scripting_start"]["equipped"] is False,markers
        assert markers["scripting_update"]["pistolOnGround"] is True,markers
        assert "Pistol" in markers["scripting_update"]["worldEntity"],markers
        assert markers["scripting_update"]["frames"]==5,markers
        assert markers["scripting_stop"]["phase"]=="stop",markers
        print(json.dumps({"native_runtime":"PASS",
            "scenario":"unarmed player and pistol world pickup on Vulkan",
            "skydome_pass":skydome_ok,
            "markers":markers,"log_tail":loglines[-8:]},ensure_ascii=False))

if __name__=="__main__":
    candidate=Path(sys.argv[1] if len(sys.argv)>1 else
        ROOT/"_qa_editor_mixed"/"northstarcpp_player.exe")
    run(candidate)
