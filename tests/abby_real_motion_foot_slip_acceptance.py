"""Native V8/Jolt/Vulkan QA: real Pawn translation + YCD turn foot slip.

Unlike synthetic direction-state checks, this uses Player.move(worldX,worldZ)
and verifies measured native Jolt velocities. It runs on an isolated project
copy and never changes authored assets.
"""
from __future__ import annotations
import json
import math
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker

QA=r"""
const qaTravel={elapsed:0,root:-1,motions:[],plays:[],rotations:[]};
const actual=Scene.playAnimation;
Scene.playAnimation=function(index,ref,rate) {
    if(index===qaTravel.root && ref.includes("turn-"))
        qaTravel.plays.push({time:qaTravel.elapsed,clip:ref});
    return actual.call(this,index,ref,rate);
};
const rotate=Scene.rotateStatic;
Scene.rotateStatic=function(index,angles) {
    if(index===qaTravel.root)
        qaTravel.rotations.push({time:qaTravel.elapsed,yaw:angles.y});
    return rotate.call(this,index,angles);
};
Events.on("start",()=>{
    qaTravel.root=Scene.findByName("SkeletalMesh")?.index??-1;
    if(qaTravel.root<0)throw Error("Missing skinned mesh");
    Camera.setAngles(0,0);
});
Events.on("update",dt=>{
    qaTravel.elapsed+=dt;
    const t=qaTravel.elapsed;
    if(t<.4)Player.move(0,0);
    else if(t<3.5)Player.move(1,0);
    else if(t<7.1)Player.move(0,-1);
    else Player.move(0,0);
    const state=Player.motionState();
    if(state &&qaTravel.motions.length<550) {
        const pos=Scene.findPawn()?.position;
        qaTravel.motions.push({t,
            x:state.velocity.x,z:state.velocity.z,
            grounded:state.grounded,
            px:pos?.x,pz:pos?.z});
    }
    if(t>7.4) {
        engine.storage.saves.write("actual_foot_motion",JSON.stringify(qaTravel));
        engine.session.lifecycle.quit();
    }
});
"""
def run(player:Path,timeout=42,contact_sidecar:Path|None=None,prepare_project=None):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-real-foot-",ignore_cleanup_errors=True) as folder:
        tmp=Path(folder)
        project=tmp/"game"
        selected=os.environ.get("NORTHSTARCPP_QA_PROJECT","AbbyPistolDemo")
        if selected not in ("AbbyPistolDemo","NorthStarFirstPersonPlatform"):
            raise ValueError("Unsupported QA project: "+selected)
        shutil.copytree(ROOT.parent/"Projects"/selected,project)
        if prepare_project is not None:
            prepare_project(project)
        if contact_sidecar is not None:
            source=contact_sidecar.resolve(strict=True)
            destination=project/"assets/characters/abby/animations/mm-explore.ycd.contacts.xml"
            destination.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(source,destination)
        main=project/"assets/scripts/main.js"
        main_source=main.read_text("utf-8")
        if os.environ.get("NORTHSTARCPP_QA_IMPORT_WEAPON_CONTROLLER")=="1":
            old="Events, PlayerCharacterVisual } from"
            assert main_source.count(old)==1,"QA import contract changed"
            main_source=main_source.replace(old,
                "Events, PlayerCharacterVisual, WeaponController } from",1)
        main.write_text(main_source+"\n"+QA,encoding="utf-8")
        local=tmp/"LocalAppData";local.mkdir()
        logs=tmp/"logs";logs.mkdir()
        env=os.environ.copy()
        env.update(LOCALAPPDATA=str(local),
            NORTHSTARCPP_LOG_DIRECTORY=str(logs),
            NORTHSTARCPP_RENDER_PROVIDER="vulkan",
            NORTHSTARCPP_PHYSICS_PROVIDER="jolt",
            NORTHSTARCPP_ENDORPHIN_FOOT_QA="1")
        cmd=[str(player),"--explore",
             "--scene",str((project/"main.nscn").resolve()),
             "--shared-assets",str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())]
        out=tmp/"stdout.log";err=tmp/"stderr.log"
        with out.open("wb") as output,err.open("wb") as errors:
            child=subprocess.Popen(cmd,stdout=output,stderr=errors,
                cwd=player.parent,env=env)
            try:child.wait(timeout)
            except subprocess.TimeoutExpired:
                child.kill();child.wait(5)
                log=err.read_text(errors="replace")
                raise RuntimeError("Real Jolt movement QA timed out: "+log[-5000:])
        log=err.read_text(errors="replace")
        if child.returncode:
            raise RuntimeError(f"Player exited {child.returncode}: {log[-5000:]}")
        state=read_marker(local,"actual_foot_motion")
        max_turn_requests=int(os.environ.get("NORTHSTARCPP_QA_MAX_TURN_REQUESTS","0"))
        if max_turn_requests:
            assert len(state["plays"])<=max_turn_requests,(
                "Turn clip restarted during physical locomotion",state["plays"])
        motions=state["motions"]
        real=[m for m in motions if abs(m["x"])+abs(m["z"])>1.0]
        assert len(real)>20,("Jolt never moved the Pawn",motions[:25])
        peak_speed=max(math.hypot(row["x"],row["z"]) for row in motions)
        minimum=float(os.environ.get("NORTHSTARCPP_QA_MIN_SPEED","0"))
        assert peak_speed>=minimum,("Expected gait speed not reached",peak_speed,minimum)
        sx=motions[-1]["px"]-motions[0]["px"]
        sz=motions[-1]["pz"]-motions[0]["pz"]
        assert abs(sx)+abs(sz)>1,("No actual world displacement",sx,sz)
        samples=[(c,float(a),float(b)) for c,a,b in re.findall(
            r"\[QA\] \[engine\.endorphin\.foot\] entity=\d+"
            r" chain=(\w+) pre=([0-9.]+) post=([0-9.]+)",log)]
        assert len(samples)>15,("Grounded foot IK did not run",log[-4200:])
        before=[s[1] for s in samples]
        post=sorted(s[2] for s in samples)
        release_count=len(re.findall(
            r"\[QA\] \[engine\.endorphin\.release\]",log))
        sole=[(name,int(stance),int(locked),int(heel),int(toe),
                float(hs),float(ts),float(hg),float(tg))
              for name,stance,locked,heel,toe,hs,ts,hg,tg
              in re.findall(
                  r"\[QA\] \[engine\.endorphin\.sole\] entity=\d+"
                  r" chain=(\w+) stance=(\d+) planted=(\d+)"
                  r" heel_hit=(\d+) toe_hit=(\d+)"
                  r" heel_slip=([0-9.]+) toe_slip=([0-9.]+)"
                  r" heel_gap=([0-9.]+) toe_gap=([0-9.]+)",log)]
        assert len(sole)>100,("Missing whole-frame sole telemetry",log[-3500:])
        planted_sole=[s for s in sole if s[2]]
        valid_heel=sorted(s[5] for s in planted_sole if s[3])
        valid_toe=sorted(s[6] for s in planted_sole if s[4])
        assert valid_heel and valid_toe,"No planted heel or toe samples"
        ratio=lambda pred:round(sum(bool(pred(s)) for s in sole)/len(sole),4)
        percentile=lambda values:round(values[int(.95*(len(values)-1))],5)
        sole_metrics={
            "all_foot_frames":len(sole),
            "authored_stance_duty":ratio(lambda s:s[1]),
            "actual_planted_duty":ratio(lambda s:s[2]),
            "jolt_support_duty":ratio(lambda s:s[3] or s[4]),
            "near_sole_duty_10cm":ratio(
                lambda s:(s[3] and s[7]<.10) or
                         (s[4] and s[8]<.10)),
            "stance_and_near_duty":ratio(
                lambda s:s[1] and
                  ((s[3] and s[7]<.10) or(s[4] and s[8]<.10))),
            "heel_slip_p95_m":percentile(valid_heel),
            "toe_slip_p95_m":percentile(valid_toe),
            "heel_slip_max_m":round(valid_heel[-1],5),
            "toe_slip_max_m":round(valid_toe[-1],5)}
        required_duty=float(os.environ.get("NORTHSTARCPP_QA_MIN_PLANTED_DUTY","0"))
        if required_duty>0:
            assert sole_metrics["actual_planted_duty"]>=required_duty,(
                "Insufficient physically planted heel/toe contacts",sole_metrics)
        slip_limit=float(os.environ.get("NORTHSTARCPP_QA_MAX_SLIP_P95","0"))
        if slip_limit>0:
            assert max(sole_metrics["heel_slip_p95_m"],
                       sole_metrics["toe_slip_p95_m"]) <= slip_limit,(
                "Planted sole slip exceeds authored animation budget",sole_metrics)
        print(json.dumps({
            "native_real_move":"PASS","providers":"Vulkan + Jolt",
            "velocity_samples":len(real),
            "peak_planar_speed_mps":round(peak_speed,3),
            "displacement_x_m":round(sx,2),
            "displacement_z_m":round(sz,2),
            "turn_clip_requests":len(state["plays"]),
            "turn_diagnostics":state["plays"][:20] if os.environ.get("NORTHSTARCPP_QA_CLIP_DIAG") else [],
            "foot_contacts":len(post),"sole":sole_metrics,"foot_unreachable_releases":release_count,
            "pre_mean_m":round(statistics.mean(before),5),
            "post_mean_m":round(statistics.mean(post),5),
            "post_p95_m":round(post[int(.95*(len(post)-1))],5),
            "post_max_m":round(max(post),5)},ensure_ascii=False))
if __name__=="__main__":
    run(Path(sys.argv[1]) if len(sys.argv)>1 else
        ROOT/"out/build/northstarcpp_player.exe",
        contact_sidecar=Path(sys.argv[2]) if len(sys.argv)>2 else None)
