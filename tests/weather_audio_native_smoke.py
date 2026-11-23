"""Runtime smoke: default SDK weather audio with a temporary GTA V weather scene."""
import json,os,subprocess,tempfile,shutil,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT.parent/"Projects/AbbyPistolDemo"
PLAYER=ROOT/"out/build/northstarcpp_player.exe"
OUT=ROOT/"out/qa_weather_audio"
OUT.mkdir(parents=True,exist_ok=True)
QA=r"""
const WA=NorthStar.modules.engine;
WA.Sky.setWeatherPreset("storm",0);
WA.Logger.info("[WEATHER QA] preset="+WA.Sky.state().preset);
let weatherQaAge=0, weatherQaLogged=false;
WA.Events.on("update",dt=>{
  weatherQaAge+=Number(dt)||0;
  if(!weatherQaLogged && weatherQaAge>3.5){
    weatherQaLogged=true;
    const s=WA.Sky.state();
    const a=WA.SkyWeatherAudio.status();
    WA.Logger.info("[WEATHER QA] status="+JSON.stringify(a)+
      " snapshot="+JSON.stringify({preset:s.preset,rain:s.rainIntensity,
        gust:s.windGustiness,flash:s.lightningFlash}));
  }
});
"""
with tempfile.TemporaryDirectory(prefix="northstar-weather-qa-") as tmp:
    temp=Path(tmp);game=temp/"game"
    shutil.copytree(SOURCE,game)
    # GTA V audio is developer-local and excluded from distributable NSP.
    private_bank=ROOT/"engine/northstarcpp/resources/sharedAssets/audio/weather/weather.nac"
    local_bank=game/"assets/audio/weather/weather.nac"
    local_bank.parent.mkdir(parents=True,exist_ok=True)
    # Optional QA mode verifies the real sharedAssets mount with no project copy.
    if os.environ.get("NORTHSTARCPP_QA_SHARED_WEATHER_ONLY")!="1":
        shutil.copy2(private_bank,local_bank)
    main=game/"assets/scripts/main.js"
    weather_source=(ROOT/"engine/northstarcpp/resources/sharedAssets/api/sky/weather_audio.js").read_text("utf8")
    bindings="(()=>{const Audio=NorthStar.modules.engine.Audio;const Sky=NorthStar.modules.engine.Sky;const Events=NorthStar.modules.engine.Events;const Logger=NorthStar.modules.engine.Logger;"
    main.write_text(main.read_text("utf8")+"\n"+bindings+"\n"+weather_source+"\nSkyWeatherAudio.install();globalThis.WeatherQaDriver=SkyWeatherAudio;})();\n"+QA.replace("WA.SkyWeatherAudio.status()","globalThis.WeatherQaDriver.status()"),encoding="utf8")
    (temp/"logs").mkdir();(temp/"local").mkdir()
    env=os.environ.copy()
    env.update({"LOCALAPPDATA":str(temp/"local"),
       "NORTHSTARCPP_LOG_DIRECTORY":str(temp/"logs"),
       "NORTHSTARCPP_RENDER_PROVIDER":"d3d12",
       "NORTHSTARCPP_PHYSICS_PROVIDER":"jolt"})
    cmd=[str(PLAYER),"--explore","--scene",str(game/"main.nscn"),
         "--shared-assets",str(ROOT/"engine/northstarcpp/resources/sharedAssets")]
    with (OUT/"stdout.log").open("wb") as so,(OUT/"stderr.log").open("wb") as se:
        p=subprocess.Popen(cmd,cwd=PLAYER.parent,env=env,stdout=so,stderr=se)
        try:time.sleep(19)
        finally:
            if p.poll() is None:
                p.terminate()
                try:p.wait(timeout=5)
                except subprocess.TimeoutExpired:p.kill()
    logs=[]
    for f in list((temp/"logs").rglob("*.log"))+[OUT/"stdout.log",OUT/"stderr.log"]:
        if f.is_file():
            logs.extend(x.strip() for x in f.read_text("utf8",errors="replace").splitlines()
                if "[WEATHER QA]" in x or "SkyWeatherAudio" in x or "weather.nac" in x)
    log=list(dict.fromkeys(logs))
    report={"runtime_messages":log[-30:],"logs":[str(OUT/"stdout.log"),str(OUT/"stderr.log")]}
    (OUT/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf8")
    print(json.dumps(report,ensure_ascii=False,indent=2))
    if not any("[WEATHER QA] status=" in x for x in log):
        raise SystemExit(1)
