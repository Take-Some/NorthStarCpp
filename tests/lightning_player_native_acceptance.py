"""Execute a live Player + Jolt lightning/audio acceptance on a temporary scene."""
import json,os,subprocess,tempfile,shutil,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo"
PLAYER=ROOT/"out/build/northstarcpp_player.exe"
OUT=ROOT/"out/qa_lightning_player"
OUT.mkdir(parents=True,exist_ok=True)
QA=r"""
(()=>{
const NS=NorthStar.modules.engine;
let elapsed=0,started=false,stamped=false,lastReport=0;
NS.Events.on("update",dt=>{
  elapsed+=Number(dt)||0;
  if(!started&&elapsed>.6){
    started=true;
    try{
      NS.Sky.enable(true);
      const eye=NS.Player.eye();
      const position={x:eye.x+343.2,y:eye.y,z:eye.z};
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
  script=game/"assets/scripts/main.js"
  script.write_text(script.read_text("utf8")+"\n"+QA,encoding="utf8")
  (work/"logs").mkdir();(work/"local").mkdir()
  env=os.environ.copy()
  env.update({"LOCALAPPDATA":str(work/"local"),
    "NORTHSTARCPP_LOG_DIRECTORY":str(work/"logs"),
    "NORTHSTARCPP_RENDER_PROVIDER":"d3d12",
    "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt"})
  cmd=[str(PLAYER),"--explore","--scene",str(game/"main.nscn"),
       "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
  with (OUT/"stdout.log").open("wb") as so,(OUT/"stderr.log").open("wb") as se:
   proc=subprocess.Popen(cmd,cwd=PLAYER.parent,env=env,stdout=so,stderr=se)
   try:time.sleep(13)
   finally:
    if proc.poll() is None:
     proc.terminate()
     try:proc.wait(timeout=4)
     except subprocess.TimeoutExpired:proc.kill()
  messages=[]
  for file in list((work/"logs").rglob("*.log"))+[OUT/"stdout.log",OUT/"stderr.log"]:
   if file.is_file():
    messages.extend(t.strip() for t in file.read_text("utf8",errors="replace").splitlines()
      if "[LIGHTNING QA]" in t or "audio/weather/thunder_field_cc0" in t)
  report={"lines":list(dict.fromkeys(messages))[-40:],
          "stdout":str(OUT/"stdout.log"),"stderr":str(OUT/"stderr.log")}
  (OUT/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf8")
  print(json.dumps(report,ensure_ascii=False,indent=2))
  if not any("registered=" in line for line in messages):return 1
  if not any("lastStrikeId=1" in line and "delay=" in line for line in messages):return 2
  return 0
if __name__=="__main__":raise SystemExit(main())
