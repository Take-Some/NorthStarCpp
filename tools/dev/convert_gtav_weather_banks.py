"""Decode locally extracted GTA V weather AWC banks; keys stay in out/.
No game data or game keys are committed/distributed by this script.
"""
from pathlib import Path
import os,subprocess,json,shutil,wave
ROOT=Path(__file__).resolve().parents[2]
IMPORT=ROOT/"out/weather_audio_import"
RAGEKIT=Path(r"C:\Users\Kayla\Documents\NorthStar\Tools\third_party\ragekit\build\rk.exe")
HOME=IMPORT/"key_home"
KEYS=HOME/".ragekit/keys"
KEYS.mkdir(parents=True,exist_ok=True)
for f in (IMPORT/"local_keys").glob("*.dat"):
    shutil.copy2(f,KEYS/f.name)
env=dict(os.environ, USERPROFILE=str(HOME))
sources=sorted((IMPORT/"awc").rglob("*.awc"))
results=[]
for f in sources:
    target=IMPORT/"wav"/f.stem
    target.mkdir(parents=True,exist_ok=True)
    run=subprocess.run([str(RAGEKIT),"awc","wav",str(f),str(target)],
        capture_output=True,text=True,env=env,timeout=75)
    decoded=[]
    for sample in sorted(target.glob("*.wav")):
        with wave.open(str(sample),"rb") as w:
            decoded.append({"file":sample.name,"sample_rate":w.getframerate(),
                "channels":w.getnchannels(),"duration_seconds":round(w.getnframes()/w.getframerate(),3),
                "bytes":sample.stat().st_size})
    results.append({"awc":f.name,"success":run.returncode==0,
        "stdout":run.stdout[:5000],"stderr":run.stderr[:1200],"samples":decoded})
    print(f.name, "exit",run.returncode,"samples",len(decoded),
        "err",run.stderr[:200])
(IMPORT/"decode_report.json").write_text(json.dumps(results,indent=2),encoding="utf8")
print("Total WAV streams:",sum(len(r["samples"]) for r in results))
