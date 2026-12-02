"""Execute a live Player + Jolt lightning/audio acceptance on a temporary scene."""
import json,os,subprocess,tempfile,shutil,time,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo"
PLAYER=Path(os.environ.get("NORTHSTARCPP_QA_PLAYER",str(ROOT/"out/build/northstarcpp_player.exe"))).resolve()
PROVIDER=sys.argv[1] if len(sys.argv)>1 else "d3d12"
MODE=sys.argv[2] if len(sys.argv)>2 else "spatial"
OUT=ROOT/"out/qa_spatial_rendering"/PROVIDER/MODE
OUT.mkdir(parents=True,exist_ok=True)
(OUT/"lightning.bmp").unlink(missing_ok=True)
QA=r"""
(()=>{
const N=NorthStar.modules.engine;
const play=N.Audio.playVoice;
N.Audio.playVoice=function(req,...args){
 const v=play.call(this,req,...args);
 if(req?.clip==="thunder_clap")N.Logger.info("[SPATIAL QA] VOICE="+JSON.stringify({id:v.id,position:req.position,time:N.Sky.state().worldSeconds}));
 return v;
};
let elapsed=0,done=false;
N.Events.on("update",dt=>{
 elapsed+=Number(dt)||0;
 if(done||elapsed<.65)return;
 done=true;
 try {
  N.Sky.enable(true);
  N.Sky.setTimeOfDay(12,0);
  N.Sky.setWeatherPreset("clear");
  const eye=N.Player.eye();
  const p={x:eye.x+4000,y:eye.y,z:eye.z-1600};
  N.Sky.configureAtmosphere(MODE==="spatial"?[
   {kind:"storm_cell",id:101,x:p.x,z:p.z,radiusM:1800,radiusZM:1350,humidity:.96,preset:"storm",cloudBaseM:1800},
   {kind:"storm_cell",id:102,x:eye.x+6000,z:eye.z-3400,radiusM:1150,humidity:.94,preset:"rain",cloudBaseM:1900}
  ]:[]);
  N.Camera.lookAt("spatialQA",eye,{x:eye.x+3000,y:eye.y+450,z:eye.z},{fovY:72,priority:20,blendSeconds:0});
  const a=N.Sky.registerLightningStrike({x:eye.x+200,y:eye.y,z:eye.z-80});
  const b=N.Sky.registerLightningStrike({x:eye.x+260,y:eye.y,z:eye.z+80});
  const s=N.Sky.state(),near=N.Sky.atmosphereAt(eye),far=N.Sky.atmosphereAt(p);
  if(!Array.isArray(s.lightningStrikes)||s.lightningStrikes.length!==2||a.id===b.id||near.rainIntensity!==0||
      (MODE==="spatial"?far.rainIntensity<.99:far.rainIntensity!==0))
    throw Error(JSON.stringify({near,far,strikes:s.lightningStrikes}));
  N.Logger.info("[SPATIAL QA] PASS="+JSON.stringify({near,far,strikes:s.lightningStrikes}));
 }catch(e){N.Logger.warn("[SPATIAL QA] FAIL="+String(e));}
});
})();
""".replace("MODE",json.dumps(MODE))
def main():
 with tempfile.TemporaryDirectory(prefix="northstar-lightning-qa-") as tmp:
  work=Path(tmp); game=work/"game"
  shutil.copytree(SOURCE,game)
  p=game/"northstarcpp.project.json"
  cfg=json.loads(p.read_text("utf8"));cfg["providers"]["engine.render"]=PROVIDER;p.write_text(json.dumps(cfg),encoding="utf8")
  script=game/"assets/scripts/main.js"
  script.write_text(script.read_text("utf8")+"\n"+QA,encoding="utf8")
  (work/"logs").mkdir();(work/"local").mkdir()
  env=os.environ.copy()
  env.update({"LOCALAPPDATA":str(work/"local"),
    "NORTHSTARCPP_LOG_DIRECTORY":str(work/"logs"),
    "NORTHSTARCPP_RENDER_PROVIDER":PROVIDER,
    "NORTHSTARCPP_ENABLE_HDR":"1",
    "NORTHSTARCPP_ENABLE_VULKAN_HDR":"1",
    "NORTHSTARCPP_ENABLE_BLOOM":"1",
    "NORTHSTARCPP_HDR_AUTO_EXPOSURE":"0",
    "NORTHSTARCPP_VULKAN_BLOOM_STRENGTH":"0.18",
    "NORTHSTARCPP_VULKAN_BLOOM_THRESHOLD":"1.05",
    "NORTHSTARCPP_VULKAN_BLOOM_KNEE":"0.525",
    "NORTHSTARCPP_DISABLE_STARTUP_LOGOS":"1",
    "NORTHSTARCPP_QA_LIGHTNING_GPU_CAPTURE_BMP":str(OUT/"lightning.bmp"),
    "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt"})
  cmd=[str(PLAYER),"--explore","--scene",str(game/"main.nscn"),
       "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
  with (OUT/"stdout.log").open("wb") as so,(OUT/"stderr.log").open("wb") as se:
   proc=subprocess.Popen(cmd,cwd=PLAYER.parent,env=env,stdout=so,stderr=se)
   try:
    end=time.monotonic()+22
    while time.monotonic()<end and proc.poll() is None:
     time.sleep(.25)
     log=(OUT/"stderr.log").read_text("utf8",errors="replace")
     if (OUT/"lightning.bmp").exists() and log.count("[SPATIAL QA] VOICE=")>=2 and "render.emissive.qa" in log:break
   finally:
    if proc.poll() is None:
     proc.terminate()
     try:proc.wait(timeout=4)
     except subprocess.TimeoutExpired:proc.kill()
  messages=[]
  for file in list((work/"logs").rglob("*.log"))+[OUT/"stdout.log",OUT/"stderr.log"]:
   if file.is_file():
    messages.extend(t.strip() for t in file.read_text("utf8",errors="replace").splitlines()
      if "[SPATIAL QA]" in t or "audio/weather/thunder_field_cc0" in t or "final_frame_saved" in t or "GPU capture failed" in t or "render.emissive.qa" in t or "capture_requested id=" in t)
  report={"lines":list(dict.fromkeys(messages))[:60],
          "stdout":str(OUT/"stdout.log"),"stderr":str(OUT/"stderr.log")}
  (OUT/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf8")
  print(json.dumps(report,ensure_ascii=False,indent=2))
  if not any("[SPATIAL QA] PASS=" in line for line in messages):return 1
  if any("[SPATIAL QA] FAIL=" in line for line in messages):return 2
  voices={}
  for line in (OUT/"stderr.log").read_text("utf8",errors="replace").splitlines():
   if "[SPATIAL QA] VOICE=" in line:
    v=json.loads(line.split("[SPATIAL QA] VOICE=",1)[1]);voices[v["id"]]=v
  if len(voices)<2:return 3
  if not any("render.emissive.qa" in line and "invalid=0" in line for line in messages):return 4
  if not (OUT/"lightning.bmp").is_file():return 5
  return 0
if __name__=="__main__":raise SystemExit(main())
