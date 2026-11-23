"""Runtime acceptance of authored movement turns (V8 + Vulkan + Jolt).

The test temporarily supplies synthetic locomotion velocity to the script
controller, with the real rig, YCD, native renderer and turn animations.
The authored project and its original files are never modified.
"""
from __future__ import annotations
import os,json,re,statistics,shutil,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker
QA=r"""
const qaStep={elapsed:0,root:-1,plays:[],angles:[],gameplayMotion:false};
const nativeMotion=Player.motionState;
Player.motionState=function() {
    const real=nativeMotion.call(this);
    if(!real)return real;
    if(qaStep.elapsed<.65)return real;
    qaStep.gameplayMotion=true;
    const velocity=qaStep.elapsed<3.9?{x:3,y:0,z:0}:
        qaStep.elapsed<7.2?{x:0,y:0,z:-3}:{x:0,y:0,z:0};
    return {...real,grounded:true,landed:false,state:"moving",velocity};
};
const originalPlay=Scene.playAnimation;
Scene.playAnimation=function(index,reference,rate) {
    if(index===qaStep.root && reference.includes("turn-"))
        qaStep.plays.push({t:qaStep.elapsed,ref:reference});
    return originalPlay.call(this,index,reference,rate);
};
const originalRotate=Scene.rotateStatic;
Scene.rotateStatic=function(index,rotation) {
    if(index===qaStep.root)
        qaStep.angles.push({t:qaStep.elapsed,yaw:rotation.y,
                           hasFootwork:qaStep.plays.length>0});
    return originalRotate.call(this,index,rotation);
};
Events.on("start",()=>{
    qaStep.root=Scene.findByName("SkeletalMesh")?.index??-1;
    if(qaStep.root<0)throw Error("Missing native skinned mesh");
});
Events.on("update",dt=>{
    qaStep.elapsed+=dt;
    // End the check while travelling; idle camera-orbit turns are a separate test.
    if(qaStep.elapsed>7.05) {
        engine.storage.saves.write("movement_turn",JSON.stringify(qaStep));
        engine.session.lifecycle.quit();
    }
});
"""
def run(player:Path,timeout=35):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-motion-turn-",ignore_cleanup_errors=True) as directory:
        tmp=Path(directory);project=tmp/"game"
        shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",project)
        main=project/"assets/scripts/main.js"
        main.write_text(main.read_text("utf-8")+"\n"+QA,encoding="utf-8")
        local=tmp/"LocalAppData";local.mkdir()
        logs=tmp/"logs";logs.mkdir()
        env=os.environ.copy()
        env["LOCALAPPDATA"]=str(local)
        env["NORTHSTARCPP_LOG_DIRECTORY"]=str(logs)
        env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
        env["NORTHSTARCPP_RENDER_PROVIDER"]="vulkan"
        env["NORTHSTARCPP_ENDORPHIN_FOOT_QA"]="1"
        scene=project/"main.nscn"
        cmd=[str(player),"--explore","--scene",str(scene.resolve()),
            "--shared-assets",str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
        err=tmp/"stderr.log"
        with (tmp/"stdout.log").open("wb") as output,err.open("wb") as stderr:
            proc=subprocess.Popen(cmd,cwd=player.parent,env=env,stdout=output,stderr=stderr)
            try:proc.wait(timeout)
            except subprocess.TimeoutExpired:
                proc.kill();proc.wait(5)
                raise RuntimeError("Movement turn acceptance timed out: "+err.read_text(errors="replace")[-1500:])
        if proc.returncode!=0:raise RuntimeError(
            "Native Player exit="+str(proc.returncode)+": "+err.read_text(errors="replace")[-5500:])
        qa=read_marker(local,"movement_turn")
        turns=[x for x in qa["plays"] if "idle^turn-" in x["ref"]]
        assert qa["gameplayMotion"],"No synthetic motion sampled"
        assert len(turns)>=2,("Expected 90-degree movement transitions twice",qa["plays"])
        assert all("run-strafe" in x["ref"] for x in turns),turns
        angle=qa["angles"][-1]["yaw"]
        assert abs(abs(angle)-180)<5,("Character did not face reversed travel",angle,turns)
        assert all(x["hasFootwork"] or abs(x["yaw"])<.001 for x in qa["angles"]),(
            "Unanimated mesh rotation",qa["angles"][:20])
        diagnostics=err.read_text(errors="replace")
        samples=[(c,float(a),float(b)) for c,a,b in re.findall(
            r"\[QA\] \[engine\.endorphin\.foot\] entity=\d+"
            r" chain=(\w+) pre=([0-9.]+) post=([0-9.]+)",diagnostics)]
        assert len(samples)>=10,(
            "No native foot IK samples from direct YCD",diagnostics[-3500:])
        before=[s[1] for s in samples]
        after=sorted(s[2] for s in samples)
        slip={"samples":len(samples),
            "mean_pre_m":round(statistics.mean(before),5),
            "mean_post_m":round(statistics.mean(after),5),
            "p95_post_m":round(after[int(.95*(len(after)-1))],5),
            "max_post_m":round(after[-1],5)}
        slip["unreachable_releases"]=len(re.findall(
            r"\[QA\] \[engine\.endorphin\.release\]",diagnostics))
        print(json.dumps({"movement_turn":"PASS","renderer":"Vulkan",
            "physics":"Jolt","transition_count":len(turns),"foot_slip":slip,
            "final_yaw_degrees":round(angle,2),"runtime_seconds":round(qa["elapsed"],2)},
            ensure_ascii=False))
if __name__=="__main__":
    run(Path(sys.argv[1]) if len(sys.argv)>1 else ROOT/"out/build/northstarcpp_player.exe")
