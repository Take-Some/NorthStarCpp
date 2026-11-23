#!/usr/bin/env python3
"""Cook original RIFF PCM16 sound sources extracted from Unreal into NAC.

Uses NorthStar's own NAC packer/decoder rather than adding a custom runtime
audio format. Maintains a deterministic source -> NAC track-name mapping.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import wave

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
STAGING=PROJECT/"migration"/"audio_cook_staging"
EXTRACTED=PROJECT/"migration"/"extracted"/"Audio"/"Assets"/"Sounds"
OUTPUT=PROJECT/"assets"/"audio"/"actionrpg_original.nac"
PACKER=ROOT/"out"/"build"/"northstarcpp_nac_pack.exe"
REPORT=PROJECT/"migration"/"audio_nac_mapping.json"


def short_name(relative: Path) -> str:
    stem=relative.with_suffix("").as_posix()
    if len(stem.encode("utf-8"))<=47 and stem.isascii():
        return stem
    category=re.sub(r"[^a-zA-Z0-9_]", "_",relative.parts[0])[:12]
    digest=hashlib.sha1(stem.encode("utf-8")).hexdigest()[:8]
    basename=re.sub(r"[^a-zA-Z0-9_]", "_",relative.stem)[:18]
    result=category+"/"+basename+"_"+digest
    if len(result.encode("ascii"))>47:
        raise ValueError("NAC track too long")
    return result


def cook() -> dict:
    if not PACKER.is_file():
        raise FileNotFoundError("Build NorthStar NAC packer first: "+str(PACKER))
    sources=sorted(EXTRACTED.rglob("*.wav"))
    if not sources:
        raise RuntimeError("No extracted Unreal WAVE sources")
    used=set()
    mapping=[]
    for src in sources:
        relative=src.relative_to(EXTRACTED)
        name=short_name(relative)
        if name in used:
            raise ValueError("NAC track name collision: "+name)
        used.add(name)
        with wave.open(str(src),"rb") as audio:
            if (audio.getsampwidth()!=2 or audio.getnchannels() not in (1,2)
                    or not 8000<=audio.getframerate()<=192000 or
                    audio.getcomptype()!="NONE"):
                raise ValueError("Incompatible source PCM16: "+str(src))
            info={"channels":audio.getnchannels(),"rate":audio.getframerate(),
                  "frames":audio.getnframes()}
        dest=STAGING/(name+".wav")
        dest.parent.mkdir(parents=True,exist_ok=True)
        if not dest.exists():
            shutil.copy2(src,dest)
        elif dest.read_bytes()!=src.read_bytes():
            raise FileExistsError("Audio cook staging source changed: "+str(dest))
        mapping.append({"track":name,"source":src.relative_to(PROJECT).as_posix(),
                        "sha256":hashlib.sha256(src.read_bytes()).hexdigest(),**info})
    if OUTPUT.exists():
        raise FileExistsError("NAC output already exists: "+str(OUTPUT))
    OUTPUT.parent.mkdir(parents=True,exist_ok=True)
    run=subprocess.run([str(PACKER),"pack",str(STAGING),str(OUTPUT)],
                       capture_output=True,text=True,timeout=80)
    if run.returncode:
        raise RuntimeError("NAC cooking failed: "+run.stderr[-2500:])
    verify=subprocess.run([str(PACKER),"verify",str(OUTPUT)],
                          capture_output=True,text=True,timeout=20)
    if verify.returncode:
        raise RuntimeError("NAC verification failed: "+verify.stderr[-1800:])
    report={"schema":"northstar.actionrpg.audio.v1",
            "output":OUTPUT.relative_to(PROJECT).as_posix(),
            "native_sha256":hashlib.sha256(OUTPUT.read_bytes()).hexdigest(),
            "tracks":mapping,
            "cook_message":run.stdout.strip(),
            "verify_message":verify.stdout.strip()}
    REPORT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",
                      encoding="utf-8")
    return {"tracks":len(mapping),"bytes":OUTPUT.stat().st_size,
            "pack":run.stdout.strip(),"verify":verify.stdout.strip(),
            "report":str(REPORT)}


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.parse_args()
    print(json.dumps(cook(),ensure_ascii=False,indent=2))
