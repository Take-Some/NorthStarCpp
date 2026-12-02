"""Live V8/Player smoke; clone fixture, never edit the original project."""
import json,os,subprocess,tempfile,shutil,time,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo"
PLAYER=ROOT/"out/build/northstarcpp_player.exe"
PROVIDER=sys.argv[1] if len(sys.argv)>1 else "d3d12"
OUT=ROOT/"out/qa_spatial_atmosphere"/PROVIDER
OUT.mkdir(parents=True,exist_ok=True)
QA=r"""
(()=>{
const NS=NorthStar.modules.engine;
let elapsed=0,start=null,point=null,complete=false;
NS.Events.on("update",dt=>{
 if(complete)return;
 elapsed+=Number(dt)||0;
 try {
  if(!point&&elapsed>.5){
   NS.Sky.enable(true);
   NS.Sky.setWeatherPreset("clear");
   point=NS.Player.eye();
   NS.Sky.configureAtmosphere([{kind:"storm_cell",id:17,x:point.x,z:point.z,
     radiusM:45,velocityX:30,humidity:.96,cloudBaseM:1600,preset:"storm"}]);
   start=NS.Sky.state().worldSeconds;
   const near=NS.Sky.atmosphereAt(point);
   const far=NS.Sky.atmosphereAt({x:point.x-300,y:point.y,z:point.z});
   if(!(near.rainIntensity>.98&&far.rainIntensity===0&&near.featureId===17&&
        near.pressureHpa<far.pressureHpa&&near.dewPointCelsius<=near.airTemperatureCelsius))
      throw Error("Spatial weather sample mismatch "+JSON.stringify({near,far}));
   NS.Logger.info("[ATMOSPHERE QA] INITIAL="+JSON.stringify({near,far}));
  }
  if(point&&NS.Sky.state().worldSeconds-start>2.1){
   const age=NS.Sky.state().worldSeconds-start;
   const old=NS.Sky.atmosphereAt(point);
   const moved=NS.Sky.atmosphereAt({x:point.x+30*age,y:point.y,z:point.z});
   if(!(old.rainIntensity===0&&moved.rainIntensity>.98&&moved.featureId===17))
       throw Error("Advection mismatch "+JSON.stringify({age,old,moved}));
   NS.Sky.clearAtmosphere();
   if(NS.Sky.atmosphereAt({x:point.x+30*age,y:point.y,z:point.z}).rainIntensity!==0)
       throw Error("Clear failed");
   NS.Logger.info("[ATMOSPHERE QA] PASS="+JSON.stringify({age,old,moved}));
   complete=true;
  }
 }catch(e){NS.Logger.warn("[ATMOSPHERE QA] FAIL="+String(e));complete=true;}
});
})();
"""
with tempfile.TemporaryDirectory(prefix="northstar-atmosphere-qa-") as tmp:
 work=Path(tmp);game=work/"game";shutil.copytree(SOURCE,game)
 p=game/"northstarcpp.project.json"
 cfg=json.loads(p.read_text("utf8"));cfg["providers"]["engine.render"]=PROVIDER
 p.write_text(json.dumps(cfg),encoding="utf8")
 script=game/"assets/scripts/main.js";script.write_text(script.read_text("utf8")+"\n"+QA,encoding="utf8")
 (work/"logs").mkdir();(work/"local").mkdir()
 env=os.environ.copy();env.update({"LOCALAPPDATA":str(work/"local"),
  "NORTHSTARCPP_LOG_DIRECTORY":str(work/"logs"),"NORTHSTARCPP_RENDER_PROVIDER":PROVIDER,
  "NORTHSTARCPP_DISABLE_STARTUP_LOGOS":"1","NORTHSTARCPP_PHYSICS_PROVIDER":"jolt"})
 with (OUT/"stdout.log").open("wb") as so,(OUT/"stderr.log").open("wb") as se:
  proc=subprocess.Popen([str(PLAYER),"--explore","--scene",str(game/"main.nscn"),
   "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")],
   cwd=PLAYER.parent,env=env,stdout=so,stderr=se)
  try:
   end=time.monotonic()+22
   while time.monotonic()<end and proc.poll() is None:
    time.sleep(.25)
    logs=(OUT/"stderr.log").read_text("utf8",errors="replace")
    if "[ATMOSPHERE QA] PASS=" in logs or "[ATMOSPHERE QA] FAIL=" in logs:break
  finally:
   if proc.poll() is None:
    proc.terminate()
    try:proc.wait(timeout=4)
    except subprocess.TimeoutExpired:proc.kill();proc.wait()
 logs=(OUT/"stderr.log").read_text("utf8",errors="replace")
 lines=[line for line in logs.splitlines() if "[ATMOSPHERE QA]" in line]
 print("\n".join(lines))
 (OUT/"report.json").write_text(json.dumps({"provider":PROVIDER,"lines":lines},indent=2),encoding="utf8")
 sys.exit(0 if any("PASS=" in l for l in lines) and not any("FAIL=" in l for l in lines) else 1)
