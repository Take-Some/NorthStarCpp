"""Execute a live Player + Jolt lightning/audio acceptance on a temporary scene."""
import json,os,subprocess,tempfile,shutil,time,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo"
PLAYER=Path(os.environ.get("NORTHSTARCPP_QA_PLAYER",str(ROOT/"out/build/northstarcpp_player.exe"))).resolve()
PROVIDER=sys.argv[1] if len(sys.argv)>1 else "d3d12"
OUT=ROOT/"out/qa_lightning_gpu"/PROVIDER
OUT.mkdir(parents=True,exist_ok=True)
(OUT/"lightning.bmp").unlink(missing_ok=True)
QA=r"""
(()=>{
const NS=NorthStar.modules.engine;
const play=NS.Audio.playVoice;
NS.Audio.playVoice=function(req,...args){
 const v=play.call(this,req,...args);
 if(req?.clip==="thunder_clap")NS.Logger.info("[LIGHTNING QA] VOICE="+JSON.stringify({id:v.id,asset:req.asset,clip:req.clip,position:req.position,profile:req.spatialProfile,time:NS.Sky.state().worldSeconds}));
 return v;
};
let elapsed=0,started=false,stamped=false,lastReport=0;
NS.Events.on("update",dt=>{
  elapsed+=Number(dt)||0;
  if(!started&&elapsed>.45){
    started=true;
    try{
      NS.Sky.enable(true);
      const eye=NS.Player.eye();
      const position={x:eye.x+343.2,y:eye.y,z:eye.z};
      NS.Camera.lookAt("lightningQA",eye,{x:position.x,y:position.y+90,z:position.z},{fovY:72,priority:20,blendSeconds:0});
      const strike=NS.Sky.registerLightningStrike(position);
      const snapshot=NS.Sky.state();
      NS.Logger.info("[LIGHTNING QA] registered="+JSON.stringify(strike)+
         " listener="+JSON.stringify(eye)+
         " skyStrike="+JSON.stringify(snapshot.lightningStrike)+
         " worldSeconds="+snapshot.worldSeconds);
    }catch(e){NS.Logger.warn("[LIGHTNING QA] register ERROR="+e);}
  }
  if(started&&elapsed-lastReport>.30){
    lastReport=elapsed;
    const a=NS.SkyWeatherAudio.status(),s=NS.Sky.state();
    NS.Logger.info("[LIGHTNING QA] elapsed="+elapsed.toFixed(3)+
       " lastStrikeId="+a.lastStrikeId+" pending="+a.pendingThunder+
       " speed="+(a.lastPropagation?.soundSpeedMps??0)+
       " distance="+(a.lastPropagation?.distanceMeters??0)+
       " delay="+(a.lastPropagation?.delaySeconds??0)+
       " audioAvailable="+a.available+
       " resolved="+s.lightningStrike?.resolved);
  }
});
})();
"""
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
     if (OUT/"lightning.bmp").exists() and "VOICE=" in log and "render.emissive.qa" in log:break
   finally:
    if proc.poll() is None:
     proc.terminate()
     try:proc.wait(timeout=4)
     except subprocess.TimeoutExpired:proc.kill()
  messages=[]
  for file in list((work/"logs").rglob("*.log"))+[OUT/"stdout.log",OUT/"stderr.log"]:
   if file.is_file():
    messages.extend(t.strip() for t in file.read_text("utf8",errors="replace").splitlines()
      if "[LIGHTNING QA]" in t or "audio/weather/thunder_field_cc0" in t or "final_frame_saved" in t or "GPU capture failed" in t or "render.emissive.qa" in t or "capture_requested id=" in t)
  report={"lines":list(dict.fromkeys(messages))[:60],
          "stdout":str(OUT/"stdout.log"),"stderr":str(OUT/"stderr.log")}
  (OUT/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf8")
  print(json.dumps(report,ensure_ascii=False,indent=2))
  if not any("registered=" in line for line in messages):return 1
  if not any("lastStrikeId=1" in line and "delay=" in line for line in messages):return 2
  if not any("VOICE=" in line for line in messages):return 3
  if not any("render.emissive.qa" in line and "invalid=0" in line for line in messages):return 4
  if not (OUT/"lightning.bmp").is_file():return 5
  return 0
if __name__=="__main__":raise SystemExit(main())
