"""V8/Jolt/Vulkan turn-in-place acceptance on a disposable AbbyPistolDemo copy.

Tracks script-to-native animation requests and visual-root yaw commands in
the real Player. Never modifies the authored project.
"""
from __future__ import annotations
import json,os,shutil,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker

QA=r"""
const qaTurn={elapsed:0,root:-1,requests:[],rotations:[],motion:[],initialYaw:0,targetYaw:0};
const cameraOriginal=Camera.angles;
Camera.angles=function() {
    const angles=cameraOriginal.call(this);
    return {...angles,yaw:qaTurn.targetYaw};
};
const playOriginal=Scene.playAnimation;
const rotateOriginal=Scene.rotateStatic;
Scene.playAnimation=function(index,reference,rate) {
    if(index===qaTurn.root && reference.includes("idle-turn"))
        qaTurn.requests.push({time:qaTurn.elapsed,clip:reference});
    return playOriginal.call(this,index,reference,rate);
};
Scene.rotateStatic=function(index,angles) {
    if(index===qaTurn.root)
        qaTurn.rotations.push({
            time:qaTurn.elapsed,yawDegrees:angles.y,
            priorFootwork:qaTurn.requests.length>0
        });
    return rotateOriginal.call(this,index,angles);
};
Events.on("start",()=>{
    const mesh=Scene.findByName("SkeletalMesh");
    if(!mesh)throw Error("Missing authored skeletal mesh");
    qaTurn.root=mesh.index;
    qaTurn.initialYaw=cameraOriginal.call(Camera).yaw;
    qaTurn.targetYaw=qaTurn.initialYaw+Math.PI/2;
    Camera.setAngles(qaTurn.targetYaw,cameraOriginal.call(Camera).pitch);
});
Events.on("update",dt=>{
    qaTurn.elapsed+=dt;
    if(qaTurn.elapsed<1.75 && qaTurn.motion.length<120){
        const s=Player.motionState();
        qaTurn.motion.push({time:qaTurn.elapsed,
            grounded:s?.grounded,state:s?.state,velocity:s?.velocity,
            y:Scene.findPawn()?.position?.y});
    }
    if(qaTurn.elapsed>=3.4) {
        engine.storage.saves.write("turn_footwork",JSON.stringify(qaTurn));
        engine.session.lifecycle.quit();
    }
});
"""
def run(player:Path,seconds=32):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-footturn-",ignore_cleanup_errors=True) as td:
        tmp=Path(td)
        project=tmp/"game"
        shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",project)
        main=project/"assets/scripts/main.js"
        main.write_text(main.read_text("utf-8")+"\n"+QA,encoding="utf-8")
        appdata=tmp/"LocalAppData"; appdata.mkdir()
        logs=tmp/"logs";logs.mkdir()
        env=os.environ.copy()
        env["LOCALAPPDATA"]=str(appdata)
        env["NORTHSTARCPP_LOG_DIRECTORY"]=str(logs)
        env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
        env["NORTHSTARCPP_RENDER_PROVIDER"]="vulkan"
        cmd=[str(player),"--explore","--scene",str((project/"main.nscn").resolve()),
             "--shared-assets",str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
        stdout=tmp/"stdout.log"; stderr=tmp/"stderr.log"
        with stdout.open("wb") as out,stderr.open("wb") as err:
            proc=subprocess.Popen(cmd,cwd=player.parent,env=env,stdout=out,stderr=err)
            try:proc.wait(timeout=seconds)
            except subprocess.TimeoutExpired:
                proc.kill();proc.wait(10)
                raise RuntimeError("Abby native turn QA timed out: "+stderr.read_text(errors="replace")[-3000:])
        errors=stderr.read_text(errors="replace")
        if proc.returncode!=0:
            raise RuntimeError("Abby native turn QA crashed: "+errors[-3500:])
        data=read_marker(appdata,"turn_footwork")
        turns=[v for v in data["requests"] if "idle-turn-90r" in v["clip"]]
        assert len(turns)==1,("Expected exactly one 90-degree footstep turn",data["requests"],data["motion"][:80])
        poses=data["rotations"]
        assert poses,("No root orientation commands captured",data)
        assert not [p for p in poses if not p["priorFootwork"] and abs(p["yawDegrees"])>.01],(
            "Camera moved visual without turn animation",poses[:10])
        assert abs(poses[-1]["yawDegrees"]-90)<3,(
            "90 degree turn did not finish with correct facing",poses[-6:])
        assert max(abs(p["yawDegrees"]-poses[i-1]["yawDegrees"])
                   for i,p in enumerate(poses) if i)>0
        assert not any("YCD animation" in line and "[WARN]" in line
                       for line in errors.splitlines()),errors[-5000:]
        print(json.dumps({"native_turn":"PASS","provider":"Vulkan + Jolt",
            "requested_clips":turns,
            "yaw_updates":len(poses),
            "final_yaw_degrees":round(poses[-1]["yawDegrees"],3),
            "elapsed":round(data["elapsed"],3)},ensure_ascii=False))
if __name__=="__main__":
    run(Path(sys.argv[1]) if len(sys.argv)>1 else ROOT/"out/build/northstarcpp_player.exe")
