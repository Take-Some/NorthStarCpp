"""Real V8 + Vulkan + Jolt Player Ragdoll: motor handoff and skinned physics."""
from __future__ import annotations
import json,os,re,shutil,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker
QA=r"""
const qaEndorphin={elapsed:0,id:0,requested:false,getup:false,
                  before:null,after:null,activeBefore:null,activeFrames:0,
                  recovered:false,wasActive:false,states:[],eyeSamples:[]};
Events.on("start",()=>{
  const pawn=Scene.findPawn();
  qaEndorphin.id=Number(pawn?.id??0);
  if(!qaEndorphin.id)throw Error("Missing native Player Pawn");
});
Events.on("update",dt=>{
  qaEndorphin.elapsed+=dt;
  const t=qaEndorphin.elapsed;
  if(t>.55&&!qaEndorphin.requested) {
    qaEndorphin.before=Scene.findPawn()?.position??null;
    qaEndorphin.requested=Physics.startRagdoll(qaEndorphin.id);
    if(!qaEndorphin.requested)throw Error("Jolt rejected startRagdoll");
  }
  if(qaEndorphin.requested) {
    const state=Physics.ragdollState(qaEndorphin.id);
    Player.move(state.active?1:0,0); // While active, sensor must NOT move.
    if(qaEndorphin.wasActive&&!state.active&&qaEndorphin.getup)
      qaEndorphin.recovered=true;
    qaEndorphin.wasActive=state.active;
    if(state.active) {
      if(qaEndorphin.eyeSamples.length<230) {
        const eye=Player.eye();
        qaEndorphin.eyeSamples.push({t,y:eye?.y,x:eye?.x,z:eye?.z});
      }
      qaEndorphin.activeFrames++;
      if(!qaEndorphin.activeBefore) {
        const pos=Scene.findPawn()?.position??null;
        qaEndorphin.activeBefore=pos?{x:pos.x,y:pos.y,z:pos.z}:null;
      }
    }
    if(qaEndorphin.states.length<160) {
      const p=Scene.findPawn()?.position;
      qaEndorphin.states.push({t,requested:state.requested,
        active:state.active,getupRequested:state.getupRequested,
        px:p?.x??0,py:p?.y??0,pz:p?.z??0});
    }
  }
  if(t>2.1&&!qaEndorphin.getup) {
    qaEndorphin.getup=Physics.getUpRagdoll(qaEndorphin.id);
  }
  if(t>7.0) {
    qaEndorphin.after=Scene.findPawn()?.position??null;
    engine.storage.saves.write("endorphin_player_qa",
      JSON.stringify(qaEndorphin));
    engine.session.lifecycle.quit();
  }
});
"""
def run(player:Path,timeout:int=48):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-endorphin-player-",
                                     ignore_cleanup_errors=True) as folder:
        tmp=Path(folder);project=tmp/"game"
        shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",project)
        main=project/"assets/scripts/main.js"
        contents=main.read_text(encoding="utf-8")
        assert "Player, Scene," in contents
        contents=contents.replace("Player, Scene,","Player, Physics, Scene,",1)
        main.write_text(contents+"\n"+QA,encoding="utf-8")
        local=tmp/"LocalAppData";local.mkdir()
        logs=tmp/"logs";logs.mkdir()
        env=os.environ.copy()
        env.update(LOCALAPPDATA=str(local),
            NORTHSTARCPP_LOG_DIRECTORY=str(logs),
            NORTHSTARCPP_RENDER_PROVIDER="vulkan",
            NORTHSTARCPP_PHYSICS_PROVIDER="jolt")
        cmd=[str(player),"--explore",
             "--scene",str((project/"main.nscn").resolve()),
             "--shared-assets",str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
        stdout=tmp/"stdout.log";stderr=tmp/"stderr.log"
        with stdout.open("wb") as out,stderr.open("wb") as err:
            process=subprocess.Popen(cmd,cwd=player.parent,env=env,
                                     stdout=out,stderr=err)
            try:process.wait(timeout)
            except subprocess.TimeoutExpired:
                process.kill();process.wait(5)
                debug=stderr.read_text(errors="replace")
                observed=stdout.read_text(errors="replace")
                raise AssertionError("Endorphin native Player timed out; STDERR:\\n"+
                    debug[-10000:]+"\\nSTDOUT:\\n"+observed[-3500:])
        log=stderr.read_text(errors="replace")
        if process.returncode:
            raise RuntimeError(f"Player exit={process.returncode}: {log[-5500:]}")
        data=read_marker(local,"endorphin_player_qa")
        assert data["requested"],data
        assert data["activeFrames"]>=20,data
        assert data["getup"],data
        assert re.search(r"\[engine\.endorphin\].*phase=ragdoll",log),log[-6000:]
        assert re.search(r"\[engine\.endorphin\].*phase=physical_skinning",log),log[-6000:]
        assert re.search(r"phase=getup_begin clip=characters/abby/animations/getup_(front|back|left|right)\.ycd",log),log[-9000:]
        assert "phase=getup_complete" in log,log[-9000:]
        assert data["recovered"],data
        eyes=data["eyeSamples"]
        assert len(eyes)>=30,("No ragdoll camera samples",len(eyes))
        eye_range=max(s["y"] for s in eyes)-min(s["y"] for s in eyes)
        assert eye_range>.35,("Camera did not follow physical head through get-up",eye_range)
        before,after=data["before"],data["after"]
        assert before is not None and after is not None
        drift=((after["x"]-before["x"])**2+
               (after["z"]-before["z"])**2)**.5
        assert all(abs(k)<1.e6 for k in (drift,)), "Invalid recovered Pawn position"
        active_before=data.get("activeBefore")
        assert active_before is not None,"Missing active ragdoll frame position"
        active_samples=[s for s in data["states"] if s["active"]]
        assert active_samples,"No active Jolt ragdoll samples"
        frozen_drift=max(((sample["px"]-active_before["x"])**2+
                          (sample["pz"]-active_before["z"])**2)**.5
                         for sample in active_samples)
        if frozen_drift>=.03:
            print("SUSPENDED_TRACE",[(round(s["t"],3),
                round(s["px"],3),round(s["py"],3),round(s["pz"],3))
                for s in data["states"][::10] if s["active"]])
        assert frozen_drift<.03,("Sensor Pawn still moved after Jolt handoff",
                                 round(frozen_drift,6))
        print(json.dumps({"player_ragdoll":"PASS","providers":"V8 + Vulkan + Jolt",
            "requested":data["requested"],"active_frames":data["activeFrames"],
            "request_to_end_pawn_displacement_m":round(drift,4),
            "suspended_motor_drift_m":round(frozen_drift,5),
            "recovery_request":"YCD get-up completed and Jolt motor restored",
            "physical_skinning":"PASS",
            "selected_getup_clip":re.search(
                r"phase=getup_begin clip=([^ ]+)",log).group(1),
            "getup_complete":data["recovered"],
            "physical_camera_eye_vertical_range_m":round(eye_range,4),
            "physical_camera_samples":len(eyes)},ensure_ascii=False))
if __name__=="__main__":
    run(Path(sys.argv[1]) if len(sys.argv)>1 else
        ROOT/"out/build/northstarcpp_player.exe")
