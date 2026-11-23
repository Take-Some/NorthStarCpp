"""Player/Jolt/V8 live gunfire acceptance on D3D12 and Vulkan.

Stages a temporary project copy. Uses production WeaponController.fire/reload,
live Camera.setAngles, scene-authored first-person visual modes and animated
Abby+weapon assets. It asserts real shots and stable equipment identity. The
companion provider GPU readback test checks visual visibility separately.
"""
from __future__ import annotations
import argparse
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

QA = r'''
class PistolContinuousRuntimeQA extends Script {
    constructor() {
        super();
        this.frame=0;
        this.shots=0;
        this.reloads=0;
        this.adsFrames=0;
        this.hipFrames=0;
        this.lookSweeps=0;
        this.initialId=null;
        this.initialVisual=null;
        this.lastError=null;
        this.done=false;
        this.lastShotFrame=-1;
        this.minAmmo=10000;
        this.maxAmmo=0;
    }
    update(dt) {
        if(this.done)return;
        ++this.frame;
        const ctrl=WeaponController.activePlayer;
        if(!ctrl?.equipped) {
            if(this.frame>75)
                throw new Error("[QA GUN] Real WeaponController did not equip by 75 ticks");
            return;
        }
        if(this.initialId===null) {
            this.initialId=ctrl.weaponIndex;
            const actor=Scene.findByName("SkeletalMesh");
            if(!actor)throw new Error("[QA GUN] Abby visual not found");
            this.initialVisual=actor.id;
            Logger.info("[QA GUN] equipped id="+this.initialId+
                " visual="+this.initialVisual);
        }
        if(ctrl.weaponIndex!==this.initialId || !Scene.get(this.initialId) ||
           Scene.findByName("SkeletalMesh")?.id!==this.initialVisual)
            throw new Error("[QA GUN] Equipped weapon or Abby visual replaced/deleted");
        const yaw=Math.sin(this.frame*0.034)*1.32;
        const pitch=Math.sin(this.frame*0.026)*1.20;
        Camera.setAngles(yaw,pitch);
        const ads=(this.frame%160)<100 && !ctrl.reloading;
        // Reproduce the actual authored ADS / hip-fire component through
        // public JS API. Do not create a second weapon or edit original assets.
        // A per-frame viewmode update may coexist with PlayerCharacterVisual.
        const visual=Scene.findByName("SkeletalMesh");
        if(!visual)throw new Error("[QA GUN] Missing live visual");
        const motion=WeaponEffects.viewMotion?.()??{};
        Scene.setVisualMode(visual.index,"first_person_body",{
            forward:ads?.52:.52,drop:ads?.115:.24,
            right:ads?.063:.12,armPitch:0,ads,
            recoilBack:motion.backMeters??0,
            recoilArm:motion.armImpulse??0,
            weaponReload:ctrl.reloading
        });
        if(ads)++this.adsFrames;else ++this.hipFrames;
        if(this.frame%50===0)++this.lookSweeps;
        if(this.frame>30 && !ctrl.reloading && this.frame%4===0) {
            if(ctrl.fire()) {
                ++this.shots;
                this.lastShotFrame=this.frame;
                Logger.info("[QA GUN] shot="+this.shots+" frame="+this.frame+
                    " ammo="+ctrl.ammo+" yaw="+yaw.toFixed(3)+
                    " pitch="+pitch.toFixed(3)+" ads="+ads);
            }
        }
        this.minAmmo=Math.min(this.minAmmo,ctrl.ammo);
        this.maxAmmo=Math.max(this.maxAmmo,ctrl.ammo);
        if(ctrl.ammo===0 && !ctrl.reloading && ctrl.reserveAmmo>0) {
            if(ctrl.reload()) {
                ++this.reloads;
                Logger.info("[QA GUN] reload="+this.reloads+" frame="+this.frame);
            }
        }
        if(this.frame===FRAME_LIMIT) {
            if(this.shots<14 || this.reloads<1 ||
               this.adsFrames<100 || this.hipFrames<50 ||
               this.lookSweeps<5)
                throw new Error("[QA GUN] Insufficient sustained firing coverage "+
                    JSON.stringify({shots:this.shots,reloads:this.reloads,
                        ads:this.adsFrames,hip:this.hipFrames,
                        sweeps:this.lookSweeps}));
            Logger.info("[QA GUN] PASS "+JSON.stringify({
                frames:this.frame,shots:this.shots,reloads:this.reloads,
                adsFrames:this.adsFrames,hipFrames:this.hipFrames,
                lookSweeps:this.lookSweeps,entity:this.initialId,
                visual:this.initialVisual,minAmmo:this.minAmmo,
                maxAmmo:this.maxAmmo
            }));
            this.done=true;
            engine.session.quit();
        }
    }
}
Factory.script(PistolContinuousRuntimeQA);
'''

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("player",type=Path)
    ap.add_argument("--backend",choices=["d3d12","vulkan"],required=True)
    ap.add_argument("--frames",type=int,default=760)
    ap.add_argument("--timeout",type=int,default=125)
    ap.add_argument("--out",type=Path,default=ROOT/"out/build/pistol_player_qa")
    args=ap.parse_args()
    if args.frames<240:raise ValueError("At least 240 frames required")
    args.out.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="northstar-live-gun-") as folder:
        work=Path(folder)
        game=work/"game"
        shutil.copytree(ROOT.parent/"Projects/NorthStarFirstPersonPlatform",game)
        mainjs=game/"assets/scripts/main.js"
        code=mainjs.read_text(encoding="utf-8")
        exact="PlayerCharacterVisual } from \"@northstar/engine\";"
        if exact not in code:raise RuntimeError("Main.js Engine import changed")
        code=code.replace(exact,
            "PlayerCharacterVisual, WeaponController, WeaponEffects } from \"@northstar/engine\";",1)
        mainjs.write_text(code+"\n"+QA.replace("FRAME_LIMIT",str(args.frames)),encoding="utf-8")
        env=os.environ.copy()
        env["NORTHSTARCPP_RENDER_PROVIDER"]=args.backend
        env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
        env["NORTHSTARCPP_LOG_DIRECTORY"]=str(work/"logs")
        env["LOCALAPPDATA"]=str(work/"local")
        env["NORTHSTARCPP_TRACE_ADS_VISIBILITY"]="1"
        env["NORTHSTARCPP_QA_WEAPON_FRAMES"]="1"
        (work/"logs").mkdir()
        (work/"local").mkdir()
        command=[
            str(args.player.resolve(strict=True)),"--explore","--scene",
            str((game/"main.nscn").resolve()),"--shared-assets",
            str((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve())
        ]
        with (args.out/f"{args.backend}.stdout.log").open("wb") as stdout, \
             (args.out/f"{args.backend}.stderr.log").open("wb") as stderr:
            proc=subprocess.Popen(command,cwd=args.player.parent,env=env,
                                  stdout=stdout,stderr=stderr)
            try:
                rc=proc.wait(timeout=args.timeout)
                timed_out=False
            except subprocess.TimeoutExpired:
                proc.kill();rc=proc.wait();timed_out=True
        logs=[]
        for path in (work/"logs").rglob("*"):
            if path.is_file() and path.suffix.lower() in (".log",".txt"):
                logs.extend(path.read_text(encoding="utf-8",errors="replace").splitlines())
        logs.extend((args.out/f"{args.backend}.stderr.log").read_text(
            encoding="utf-8",errors="replace").splitlines())
        markers=[line for line in logs if "[QA GUN]" in line]
        frustum=[line for line in logs if "attached_frustum" in line]
        visible=[int(match.group(1)) for line in frustum
                 if (match:=re.search(r"in_view=(\d+)",line))]
        (args.out/f"{args.backend}.engine.log").write_text(
            "\n".join(logs)+"\n",encoding="utf-8")
        (args.out/f"{args.backend}.markers.log").write_text(
            "\n".join(markers)+"\n",encoding="utf-8")
        report=dict(backend=args.backend,exit_code=rc,timed_out=timed_out,
                    passed=rc==0 and not timed_out and
                           any("[QA GUN] PASS" in line for line in markers) and
                           len(visible)>=400 and not any(v==0 for v in visible),
                    observed_frustum_frames=len(visible),
                    zero_visibility_frames=sum(v==0 for v in visible),
                    min_frustum_vertices=min(visible) if visible else None,
                    marker_count=len(markers),events=markers[-15:],
                    last_logs=logs[-10:])
        (args.out/f"{args.backend}.json").write_text(
            json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
        print(json.dumps(report,ensure_ascii=False))
        return 0 if report["passed"] else 1

if __name__=="__main__":
    raise SystemExit(main())
