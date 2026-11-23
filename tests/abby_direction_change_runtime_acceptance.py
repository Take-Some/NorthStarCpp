"""Real V8/Vulkan/Jolt player direction reversal and strafe stop-first QA.

The motor must brake before reversing the X and Z components. Vertical
velocity and world platform carrier velocity are separate physics concerns.
This makes a temp project copy and does not touch authored scene assets.
"""
from __future__ import annotations
import json,os,shutil,subprocess,sys,tempfile,re,math
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker

QA=r"""
const qaDirection={time:0,samples:[],changes:[]};
Events.on("start",()=>Camera.setAngles(0,0));
Events.on("update",dt=>{
  qaDirection.time+=dt;
  const t=qaDirection.time;
  const stage=t<.4?0:t<2.0?1:t<3.8?2:t<5.4?3:t<6.7?4:5;
  let dx=0,dz=0;
  if(stage===1) dx=1;            // Accelerate forward.
  if(stage===2) dx=-1;           // Full reverse: must stop first.
  if(stage===3) dz=1;            // 90 degree side-to-forward change.
  if(stage===4) dz=-1;           // Full Z reverse.
  if(qaDirection.stage!==stage) {
    qaDirection.changes.push({stage,t});
    qaDirection.stage=stage;
  }
  Player.move(dx,dz);
  const m=Player.motionState();
  const pawn=Scene.findPawn();
  if(m &&qaDirection.samples.length<950)
    qaDirection.samples.push({t,stage,cmdX:dx,cmdZ:dz,
       vx:m.velocity.x,vz:m.velocity.z,vy:m.velocity.y,
       px:pawn?.position?.x,pz:pawn?.position?.z});
  if(t>7.1) {
    engine.storage.saves.write("abby_direction_stop_first",
       JSON.stringify(qaDirection));
    engine.session.lifecycle.quit();
  }
});
"""

def check_stage(rows,old_axis,new_axis,new_sign,stage,min_previous=1.0):
    before=[row for row in rows if row["stage"]==stage-1]
    after=[row for row in rows if row["stage"]==stage]
    assert len(after)>10,(stage,len(after))
    prev=before[-5:]
    assert any(abs(r[old_axis])>min_previous for r in prev),(
        "No incoming velocity before reversal",stage,prev)
    saw_stop=False
    saw_new=False
    worst_forward=0.0
    for row in after:
        old=row[old_axis]
        new=row[new_axis]*new_sign
        if not saw_stop:
            if abs(old)<.16 and abs(row["vx"])+abs(row["vz"])<.26:
                saw_stop=True
            else:
                # Must not accelerate into the new direction while the
                # previous ground motion is still substantial.
                assert new<.16 or (old_axis==new_axis and old*new_sign<.16),(
                    "New direction started without a stop",stage,row)
        elif new>.5:
            saw_new=True
        if stage==2 and not saw_stop:
            worst_forward=max(worst_forward,row["vx"])
    assert saw_stop,("Never came fully to rest",stage,after[:18])
    assert saw_new,("Never accelerated after stopping",stage,after[-15:])
    return {"stage":stage,"samples":len(after),"stop_verified":saw_stop,
            "new_direction_verified":saw_new,
            "maximum_forward_velocity_during_braking":round(worst_forward,3)}

def run(player:Path,timeout=48):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-abby-direction-",
        ignore_cleanup_errors=True) as folder:
        tmp=Path(folder)
        project=tmp/"game"
        shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",project)
        main=project/"assets/scripts/main.js"
        main.write_text(main.read_text("utf8")+"\n"+QA,encoding="utf8")
        local=tmp/"LocalAppData";local.mkdir()
        logs=tmp/"logs";logs.mkdir()
        env=os.environ.copy()
        env.update(LOCALAPPDATA=str(local),
            NORTHSTARCPP_LOG_DIRECTORY=str(logs),
            NORTHSTARCPP_RENDER_PROVIDER="vulkan",
            NORTHSTARCPP_PHYSICS_PROVIDER="jolt",
            NORTHSTARCPP_QA_DIRECTION_STOP="1")
        cmd=[str(player),"--explore","--scene",
             str((project/"main.nscn").resolve()),
             "--shared-assets",str((ROOT/
                 "engine/northstarcpp/resources/sharedAssets").resolve())]
        output=tmp/"stdout.log";error=tmp/"stderr.log"
        with output.open("wb") as out,error.open("wb") as err:
            proc=subprocess.Popen(cmd,cwd=player.parent,env=env,
                                  stdout=out,stderr=err)
            try:proc.wait(timeout)
            except subprocess.TimeoutExpired:
                proc.kill();proc.wait(5)
                raise RuntimeError("Player reversal timed out")
        stderr=error.read_text(errors="replace")
        if proc.returncode:
            raise RuntimeError(f"Player exit {proc.returncode}: {stderr[-5000:]}")
        state=read_marker(local,"abby_direction_stop_first")
        rows=state["samples"]
        # Real Jolt position must advance a short, finite distance in the
        # PREVIOUS direction while physical braking reduces velocity.
        # Only after an actual zero-speed sample may motion reverse.
        physical_braking=[]
        for stage in (2,3,4):
            series=[row for row in rows if row["stage"]==stage]
            previous=[row for row in rows if row["stage"]==stage-1]
            assert len(series)>8 and len(previous)>4,(
                "Too few direction-change samples",stage)
            incoming=previous[-2]
            initial_speed=math.hypot(incoming["vx"],incoming["vz"])
            assert initial_speed>1.0,("Previous motion did not establish",stage)
            ux=incoming["vx"]/initial_speed
            uz=incoming["vz"]/initial_speed
            origin=series[0]
            longitudinal_distance=lambda row: (
                (row["px"]-origin["px"])*ux+
                (row["pz"]-origin["pz"])*uz)
            stop_at=None
            last_forward=0.0
            for idx,row in enumerate(series):
                if idx==0:
                    continue  # May report the previous Jolt substep.
                forward=longitudinal_distance(row)
                if stop_at is None:
                    assert forward>=last_forward-.008,(
                        "Braking teleported backwards",stage,row)
                    last_forward=forward
                    along=row["vx"]*ux+row["vz"]*uz
                    if math.hypot(row["vx"],row["vz"])<.16:
                        stop_at=idx
                    else:
                        assert along>=-.07,(
                            "Reversed velocity before reaching zero",stage,row)
            assert stop_at is not None and stop_at>1,(
                "Braking did not produce a gradual physical stop",stage,
                series[:12])
            distance=longitudinal_distance(series[stop_at])
            assert .07<distance<.70,(
                "Physical stopping distance outside natural range",stage,
                distance,series[:12])
            # There must be a real world-position pause after stopping,
            # not merely an idle pose atop a still-moving physics body.
            hold_count=0
            stopped=series[stop_at]
            for row in series[stop_at+1:stop_at+5]:
                velocity=math.hypot(row["vx"],row["vz"])
                if velocity>.16:
                    break
                hold_count+=1
                assert math.hypot(row["px"]-stopped["px"],
                                  row["pz"]-stopped["pz"])<.02,(
                    "Body drifted during its planted-foot stop",stage,row)
            assert hold_count>=1,(
                "Missing actual zero-velocity planted-foot interval",stage)
            physical_braking.append({"stage":stage,
                "coast_distance_m":round(distance,3),
                "samples_until_stop":stop_at,
                "stationary_samples_after_stop":hold_count})

        assert len(rows)>80,(len(rows),stderr[-1500:])
        stops=re.findall(
            r"phase=stopped.*?request=\(([-0-9.]+),([-0-9.]+)\)"
            r".*?relative=\(([-0-9.]+),([-0-9.]+)\)",stderr)
        assert len(stops)>=3,("No true fixed-step Jolt zero-speed stops",stops)
        for stop in stops:
            assert abs(float(stop[2]))<1.e-4 and abs(float(stop[3]))<1.e-4,(
                "Nonzero velocity in fixed-step stop event",stop)
        expected=[lambda x,z:x<-.5 and abs(z)<.1,
                  lambda x,z:abs(x)<.1 and z>.5,
                  lambda x,z:abs(x)<.1 and z<-.5]
        for predicate in expected:
            assert any(predicate(float(item[0]),float(item[1]))
                       for item in stops),("Missing stop for a new direction",stops)
        # Full X and Z reversal each require zero horizontal relative speed.
        stages=[check_stage(rows,"vx","vx",-1,2),
                check_stage(rows,"vz","vz",-1,4)]
        # 90-degree turn must not add Z until X falls to zero; the
        # reverse-test helper also validates a fixed-step right-angle turn.
        transition=[r for r in rows if r["stage"]==3]
        assert transition and any(r["vz"]>.5 for r in transition),(
            "Sideward travel never started",transition[-10:])
        print(json.dumps({"native_player_direction_change":"PASS",
            "providers":"V8 + Vulkan + Jolt",
            "samples":len(rows),"native_fixed_step_stop_events":len(stops),
            "reversals":stages,"physical_braking":physical_braking},ensure_ascii=False))
if __name__=="__main__":
    run(Path(sys.argv[1]) if len(sys.argv)>1
        else ROOT/"out/build/northstarcpp_player_ice_foot_qa.exe")
