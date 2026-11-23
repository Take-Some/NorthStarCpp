"""Real V8 + Vulkan + Jolt Abby YCD direct locomotion transition QA."""
from __future__ import annotations
import json,os,re,shutil,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker
QA=r"""
const qaGait={time:0,mesh:-1,issued:[],last:""};
const pack="characters/abby/animations/mm-explore.ycd@";
const references=[
 "abby-mm-explore-walk-loop-fw",
 "abby-mm-explore-run-loop-fw",
 "abby-mm-explore-sprint-loop-fw",
 "abby-mm-explore-run-loop-fw-90l",
 "abby-mm-explore-walk-loop-fw"
];
Events.on("start",()=>{
  qaGait.mesh=Scene.findByName("SkeletalMesh")?.index??-1;
  if(qaGait.mesh<0)throw Error("Missing Abby SkeletalMesh");
});
Events.on("update",dt=>{
 qaGait.time+=dt;
 const t=qaGait.time;
 const stage=t<.7?-1:t<1.9?0:t<3.1?1:t<4.3?2:t<5.5?3:4;
 if(stage>=0) {
   const ref=pack+references[stage];
   if(qaGait.last!==ref) {
     qaGait.issued.push({time:t,ref});
     qaGait.last=ref;
   }
   Scene.playAnimation(qaGait.mesh,ref,1);
 }
 Player.move(t<5.5?1:0,0);
 if(t>6.5) {
   engine.storage.saves.write("abby_gait_phase_qa",JSON.stringify(qaGait));
   engine.session.lifecycle.quit();
 }
});
"""
def run(player:Path,timeout=48):
    player=player.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="northstar-gait-phase-",
                                     ignore_cleanup_errors=True) as folder:
        tmp=Path(folder);project=tmp/"game"
        shutil.copytree(ROOT.parent/"Projects/AbbyPistolDemo",project)
        main=project/"assets/scripts/main.js"
        main.write_text(main.read_text(encoding="utf8")+"\n"+QA,encoding="utf8")
        local=tmp/"LocalAppData";local.mkdir()
        logs=tmp/"logs";logs.mkdir()
        env=os.environ.copy()
        env.update(LOCALAPPDATA=str(local),
            NORTHSTARCPP_LOG_DIRECTORY=str(logs),
            NORTHSTARCPP_RENDER_PROVIDER="vulkan",
            NORTHSTARCPP_PHYSICS_PROVIDER="jolt",
            NORTHSTARCPP_QA_ANIMATION_PHASE="1")
        command=[str(player),"--explore",
            "--scene",str((project/"main.nscn").resolve()),
            "--shared-assets",str((ROOT/
                "engine/northstarcpp/resources/sharedAssets").resolve())]
        output=tmp/"stdout.log";error=tmp/"stderr.log"
        with output.open("wb") as o,error.open("wb") as e:
            process=subprocess.Popen(command,cwd=player.parent,env=env,
                                     stdout=o,stderr=e)
            try:process.wait(timeout)
            except subprocess.TimeoutExpired:
                process.kill();process.wait(5)
                raise AssertionError("Native gait phase timed out")
        log=error.read_text(errors="replace")
        if process.returncode:
            raise RuntimeError(f"Native player failed {process.returncode}: {log[-5000:]}")
        report=read_marker(local,"abby_gait_phase_qa")
        matched=re.findall(r"\[QA\].*?\[engine\.animation\.phase\].*?"
            r" previous=([^ ]+) next=([^ ]+) start_s=([0-9.]+)"
            r" previous_phase=([0-9.]+)",log)
        assert len(report["issued"])>=5,report
        assert len(matched)>=3,("Native phase matching not triggered",log[-6500:])
        assert any(float(x[2])>.05 for x in matched),matched
        stalls=[(ref,float(ms)) for ref,ms in
             re.findall(r"\[PERF\] \[engine\.animation\] ycd"
                        r" ([^ ]+) ([0-9]+) ms",log)]
        print(json.dumps({
            "gait_phase_runtime":"PASS","providers":"V8 + Vulkan + Jolt",
            "issued_clips":len(report["issued"]),
            "native_phase_matches":len(matched),
            "matched_start_seconds":[float(r[2]) for r in matched],
            "cold_decode_stalls_ms":stalls
        },ensure_ascii=False))
if __name__=="__main__":
    run(Path(sys.argv[1]) if len(sys.argv)>1 else
        ROOT/"out/build/northstarcpp_player.exe")
