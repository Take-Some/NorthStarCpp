"""Install private, locally extracted GTA V weather WAVs into one NorthStar NAC.
Does not modify GTA V. Never copy the game's audio into a public release.
"""
from pathlib import Path
import json, shutil, subprocess, wave, hashlib
ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT/"out/weather_audio_import"
WAV=BASE/"wav"
STAGE=BASE/"nac_input"
TARGET=ROOT/"engine/northstarcpp/resources/sharedAssets/audio/weather/weather.nac"
PACK=ROOT/"out/build/northstarcpp_nac_pack.exe"
STAGE.mkdir(parents=True,exist_ok=True)
manifest={"license":"Rockstar Games / GTA V original game audio. Local development only. Do not redistribute.",
          "source_root":r"C:\Games\Grand Theft Auto V",
          "source_banks":[],"tracks":[],"roles":{
           "wind_base":["wind_gust"],
           "gusts":["wind_gust"],
           "storm_texture":["weather_06B8CE61","weather_11E5A7BB"],
           "rain_texture":["weather_0971E3D5","weather_139392D9"],
           "thunder":["thunder_roll_01","thunder_roll_02","thunder_roll_03"],
           "strikes":[]}}
for old in STAGE.glob("*.wav"):old.unlink()
for source in sorted(WAV.iterdir()):
    if not source.is_dir():continue
    if source.name=="ambience":continue
    if source.name=="weather":
        files=[(f,"weather_"+f.stem.replace("hash_","")) for f in sorted(source.glob("*.wav"))]
    elif source.name=="exile_1_transition_wind":
        files=[(f,"wind_gust") for f in sorted(source.glob("*.wav"))]
    else:
        files=[(f,source.name+"_"+str(i+1)) for i,f in enumerate(sorted(source.glob("*.wav")))] if source.name.startswith("lightning_strike") else [
            (f,source.name) for f in sorted(source.glob("*.wav"))] if source.name.startswith("thunder_roll") else [
            (f,source.name+"_"+str(i+1)) for i,f in enumerate(sorted(source.glob("*.wav")))]
    for original,name in files:
        with wave.open(str(original),"rb") as aud:
            seconds=round(aud.getnframes()/aud.getframerate(),3)
        shutil.copy2(original,STAGE/(name+".wav"))
        manifest["tracks"].append({"name":name,"source_bank":source.name+".awc","source_stream":original.stem,
                "seconds":seconds,"sha256":hashlib.sha256(original.read_bytes()).hexdigest()})
        if name.startswith("lightning_strike_"):manifest["roles"]["strikes"].append(name)
assert len(manifest["tracks"])>=85,len(manifest["tracks"])
manifest["source_banks"]=sorted(set(t["source_bank"] for t in manifest["tracks"]))
(BASE/"private_weather_manifest.json").write_text(json.dumps(manifest,indent=2),encoding="utf8")
if not PACK.is_file():raise FileNotFoundError("Build northstarcpp_nac_pack first")
TARGET.parent.mkdir(parents=True,exist_ok=True)
# Packer forbids overwrites; stage and verify before atomic replacement.
candidate=TARGET.with_suffix(".imported.nac")
if candidate.exists():candidate.unlink()
subprocess.run([str(PACK),"pack",str(STAGE),str(candidate)],check=True)
subprocess.run([str(PACK),"verify",str(candidate)],check=True)
candidate.replace(TARGET)
print("Installed",TARGET,"tracks",len(manifest["tracks"]),"size",TARGET.stat().st_size)
