"""Hardware Player QA for actual Jolt VFX collision counts.
Isolates the scene and writes its log under out/qa_vfx_particle_ccd.
Does not mutate project assets or original GTA material.
"""
import json,os,shutil,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/"out/qa_vfx_particle_ccd"
OUT.mkdir(parents=True,exist_ok=True)
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo"
PLAYER=ROOT/"out/build/northstarcpp_player.exe"
QA=r"""
const VFXQA=NorthStar.modules.engine;
VFXQA.Sky.setWeatherPreset("storm",0);
let vfxAge=0,vfxLogged=false;
VFXQA.Events.on("update",dt=>{
  vfxAge+=Number(dt)||0;
  if(!vfxLogged && vfxAge>6){
    vfxLogged=true;
    const stats=VFXQA.VFX.particles.stats();
    VFXQA.Logger.info("[VFX CCD QA] "+JSON.stringify(stats));
  }
});
"""
with tempfile.TemporaryDirectory(prefix="northstar-vfx-ccd-") as path:
    tmp=Path(path)
    game=tmp/"game"
    shutil.copytree(SOURCE,game)
    script=game/"assets/scripts/main.js"
    script.write_text(script.read_text("utf8")+"\n"+QA,encoding="utf8")
    (tmp/"local").mkdir()
    (tmp/"logs").mkdir()
    env=os.environ.copy()
    env.update({"LOCALAPPDATA":str(tmp/"local"),
      "NORTHSTARCPP_LOG_DIRECTORY":str(tmp/"logs"),
      "NORTHSTARCPP_RENDER_PROVIDER":"d3d12",
      "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt",
      "NORTHSTARCPP_QA_POSE_GPU_CAPTURE_BMP":str(OUT/"weather_collision.bmp"),
      "NORTHSTARCPP_QA_POSE_CAPTURE_AFTER_S":"9"})
    args=[str(PLAYER),"--explore","--scene",str(game/"main.nscn"),
      "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
    with (OUT/"stdout.log").open("wb") as stdout, (OUT/"stderr.log").open("wb") as stderr:
        p=subprocess.Popen(args,cwd=PLAYER.parent,env=env,stdout=stdout,stderr=stderr)
        try:
            time.sleep(22)
        finally:
            if p.poll() is None:
                p.terminate()
                try:p.wait(timeout=4)
                except subprocess.TimeoutExpired:p.kill()
    messages=[]
    for log in list((tmp/"logs").rglob("*.log"))+[OUT/"stdout.log",OUT/"stderr.log"]:
        if log.exists():
            messages.extend(line.strip() for line in log.read_text("utf8",errors="replace").splitlines()
                if "[VFX CCD QA]" in line or "physics provider" in line.lower())
    result={"messages":list(dict.fromkeys(messages))[-30:]}
    (OUT/"report.json").write_text(json.dumps(result,indent=2),encoding="utf8")
    print(json.dumps(result,indent=2))
    samples=[json.loads(m.split("[VFX CCD QA] ",1)[1])
        for m in messages if "[VFX CCD QA] " in m]
    if not samples or max(s.get("collisions",0) for s in samples)<=0:
        raise SystemExit("No Jolt particle collisions observed")
    if not any(s.get("backend")=="cpu-swept-physics" for s in samples):
        raise SystemExit("Incorrect particle physics backend")
    bmp=OUT/"weather_collision.bmp"
    if not bmp.is_file() or bmp.stat().st_size<1024:
        raise SystemExit("Missing native GPU scene capture")
