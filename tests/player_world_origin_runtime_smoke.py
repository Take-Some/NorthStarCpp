"""Validate the real Player V8->native World Origin bridge in a disposable scene."""
from __future__ import annotations
from pathlib import Path
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker

SCRIPT=r'''import { Events } from "@northstar/engine";
(() => {
    let frames=0;
    Events.on("start", () => {
        const epoch=engine.world.originSnapshot();
        if (!epoch || typeof epoch.revision!=="string" ||
            epoch.revision.length===0 ||
            ![...epoch.revision].every(c => c>="0" && c<="9") ||
            !epoch.position ||
            !["x","y","z"].every(k => Number.isFinite(epoch.position[k])))
            throw new Error("World Origin native snapshot is unavailable or malformed");
        engine.storage.saves.write("world_origin_snapshot",JSON.stringify(epoch));
    });
    Events.on("update", () => { if(++frames>=4) engine.session.lifecycle.quit(); });
})();'''

def main() -> int:
    if len(sys.argv)!=2:
        raise RuntimeError("Expected path to native Player executable")
    player=Path(sys.argv[1]).resolve(strict=True)
    source=ROOT.parent/"Projects/CharacterSwitchLab"
    if not (source/"main.nscn").is_file():
        raise RuntimeError("World Origin smoke fixture CharacterSwitchLab is missing")
    with tempfile.TemporaryDirectory(prefix="northstar-world-origin-") as temp:
        root=Path(temp)
        project=root/"project"
        shutil.copytree(source,project)
        scripts=project/"assets/scripts"
        scripts.mkdir(parents=True,exist_ok=True)
        (scripts/"main.js").write_text(SCRIPT,encoding="utf-8")
        (scripts/"playerConfig.js").write_text(
            "NorthStar.player.configure({enabled:false});\n",encoding="utf-8")
        appdata=root/"LocalAppData"
        appdata.mkdir()
        env=os.environ.copy()
        env["LOCALAPPDATA"]=str(appdata)
        for key in ("NORTHSTARCPP_SCRIPTING_PLUGIN",
                    "NORTHSTARCPP_V8_D8_EXECUTABLE",
                    "NORTHSTARCPP_V8_SIDECAR_WORKER"):
            env.pop(key,None)
        result=subprocess.run(
            [str(player),"--warp","--fps","--scene",str(project/"main.nscn")],
            cwd=player.parent,env=env,capture_output=True,text=True,
            errors="replace",timeout=35)
        if result.returncode:
            raise RuntimeError(
                f"Player exit {result.returncode}: {result.stderr[-2400:]}")
        if "[engine.frame] Stale/unpublished" in (result.stdout+result.stderr):
            raise RuntimeError("Stable Player scene emitted a rejected frame publication")
        epoch=read_marker(appdata,"world_origin_snapshot")
        if not isinstance(epoch.get("revision"),str) or not epoch["revision"].isdigit():
            raise RuntimeError("V8 lost origin uint64 revision")
        values=epoch["position"]
        if not all(math.isfinite(values[k]) for k in ("x","y","z")):
            raise RuntimeError("World Origin contains nonfinite coordinates")
        print("PASS Player V8 engine.world.originSnapshot():",json.dumps(epoch))
    return 0

if __name__=="__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"FAIL Player World Origin integration: {exc}",file=sys.stderr)
        raise SystemExit(1)
